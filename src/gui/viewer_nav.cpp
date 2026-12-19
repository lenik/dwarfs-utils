/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "viewer_frame.hpp"

#include "process.hpp"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/listctrl.h>
#include <wx/panel.h>
#include <wx/splitter.h>
#include <wx/srchctrl.h>
#include <wx/textctrl.h>
#include <wx/utils.h>

#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <sys/stat.h>

namespace fs = std::filesystem;

namespace dwarfs_gui {

namespace {

class TreeDirData : public wxTreeItemData {
  public:
    explicit TreeDirData(std::string rel_path, bool populated = false)
        : rel(std::move(rel_path)), loaded(populated) {}
    std::string rel;
    bool loaded;
};

std::string to_lower_str(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string format_mtime(time_t t) {
    if (t == 0) {
        return "";
    }
    struct tm tm_buf{};
    localtime_r(&t, &tm_buf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm_buf);
    return buf;
}

DirEntry make_entry(const fs::path &p, const std::string &mount_root) {
    DirEntry e;
    e.name = p.filename().string();
    e.full_path = p.string();
    std::error_code ec;
    fs::path rel = fs::relative(p, mount_root, ec);
    e.rel_path = ec ? e.name : rel.string();
    if (e.rel_path == ".") {
        e.rel_path.clear();
    }
    struct stat st{};
    if (lstat(e.full_path.c_str(), &st) == 0) {
        e.is_symlink = S_ISLNK(st.st_mode);
        e.mtime = st.st_mtime;
        if (S_ISDIR(st.st_mode)) {
            e.is_dir = true;
            e.type_label = "Folder";
        } else if (e.is_symlink) {
            struct stat tst{};
            e.is_dir = (stat(e.full_path.c_str(), &tst) == 0 && S_ISDIR(tst.st_mode));
            e.type_label = e.is_dir ? "Link (Folder)" : "Symbolic Link";
            e.size = static_cast<unsigned long long>(st.st_size);
        } else {
            e.size = static_cast<unsigned long long>(st.st_size);
            std::string ext = p.extension().string();
            if (ext.size() > 1) {
                e.type_label = to_lower_str(ext.substr(1)) + " file";
            } else {
                e.type_label = "File";
            }
        }
    }
    return e;
}

} // namespace

void ViewerFrame::bind_tree_events() {
    m_dir_tree->Bind(wxEVT_TREE_ITEM_EXPANDING, [this](wxTreeEvent &ev) {
        wxTreeItemId id = ev.GetItem();
        auto *data = dynamic_cast<TreeDirData *>(m_dir_tree->GetItemData(id));
        if (data && !data->loaded) {
            populate_tree_children(id, data->rel);
        }
    });
    m_dir_tree->Bind(wxEVT_TREE_SEL_CHANGED, [this](wxTreeEvent &ev) {
        if (m_syncing_tree) {
            return;
        }
        auto *data = dynamic_cast<TreeDirData *>(m_dir_tree->GetItemData(ev.GetItem()));
        if (data && data->rel != m_cwd) {
            navigate_to(data->rel, true);
        }
    });
}

void ViewerFrame::init_tree() {
    m_syncing_tree = true;
    m_dir_tree->DeleteAllItems();
    if (m_mount_path.empty()) {
        m_syncing_tree = false;
        return;
    }

    wxTreeItemId hidden_root = m_dir_tree->AddRoot("root");
    std::string img_name = fs::path(m_image).filename().string();
    wxTreeItemId top =
        m_dir_tree->AppendItem(hidden_root, wxString::FromUTF8(img_name.empty() ? "/" : img_name),
                               0, 0, new TreeDirData("", false));
    populate_tree_children(top, "");
    m_dir_tree->Expand(top);
    m_dir_tree->SelectItem(top);
    m_syncing_tree = false;
}

void ViewerFrame::populate_tree_children(const wxTreeItemId &parent_id, const std::string &rel) {
    if (m_mount_path.empty()) {
        return;
    }
    auto *pdata = dynamic_cast<TreeDirData *>(m_dir_tree->GetItemData(parent_id));
    if (pdata) {
        pdata->loaded = true;
    }
    m_dir_tree->DeleteChildren(parent_id);

    fs::path dir = rel.empty() ? fs::path(m_mount_path) : (fs::path(m_mount_path) / rel);
    std::error_code ec;
    std::vector<fs::path> subdirs;
    for (const auto &it : fs::directory_iterator(dir, ec)) {
        std::string nm = it.path().filename().string();
        if (!m_show_hidden && !nm.empty() && nm[0] == '.') {
            continue;
        }
        std::error_code mec;
        if (it.is_directory(mec)) {
            subdirs.push_back(it.path());
        }
    }
    std::sort(subdirs.begin(), subdirs.end(), [](const fs::path &a, const fs::path &b) {
        return to_lower_str(a.filename().string()) < to_lower_str(b.filename().string());
    });

    for (const auto &sd : subdirs) {
        std::error_code rec;
        std::string child_rel = fs::relative(sd, m_mount_path, rec).string();
        wxTreeItemId cid =
            m_dir_tree->AppendItem(parent_id, wxString::FromUTF8(sd.filename().string()), 0, 0,
                                   new TreeDirData(child_rel, false));
        // Add dummy child if subdir itself has subdirectories so expand arrow shows
        for (const auto &sub : fs::directory_iterator(sd, rec)) {
            std::error_code sec;
            if (sub.is_directory(sec)) {
                m_dir_tree->AppendItem(cid, "...");
                break;
            }
        }
    }
}

void ViewerFrame::sync_tree_selection(const std::string &rel) {
    if (!m_dir_tree->GetRootItem().IsOk()) {
        return;
    }
    wxTreeItemIdValue cookie;
    wxTreeItemId cur = m_dir_tree->GetFirstChild(m_dir_tree->GetRootItem(), cookie);
    if (!cur.IsOk()) {
        return;
    }

    m_syncing_tree = true;
    if (!rel.empty()) {
        fs::path p(rel);
        for (const auto &part : p) {
            std::string seg = part.string();
            auto *data = dynamic_cast<TreeDirData *>(m_dir_tree->GetItemData(cur));
            if (data && !data->loaded) {
                populate_tree_children(cur, data->rel);
            }
            m_dir_tree->Expand(cur);
            wxTreeItemIdValue c2;
            wxTreeItemId child = m_dir_tree->GetFirstChild(cur, c2);
            bool found = false;
            while (child.IsOk()) {
                if (m_dir_tree->GetItemText(child).ToUTF8().data() == seg) {
                    cur = child;
                    found = true;
                    break;
                }
                child = m_dir_tree->GetNextChild(cur, c2);
            }
            if (!found) {
                break;
            }
        }
    }
    m_dir_tree->SelectItem(cur);
    m_dir_tree->EnsureVisible(cur);
    m_syncing_tree = false;
}

void ViewerFrame::navigate_to(const std::string &rel, bool record_history) {
    if (record_history) {
        if (m_history_pos >= 0 && static_cast<size_t>(m_history_pos + 1) < m_history.size()) {
            m_history.erase(m_history.begin() + m_history_pos + 1, m_history.end());
        }
        if (m_history.empty() || m_history.back() != rel) {
            m_history.push_back(rel);
            m_history_pos = static_cast<int>(m_history.size()) - 1;
        }
    }
    load_directory(rel);
    sync_tree_selection(rel);
    update_nav_buttons();
}

void ViewerFrame::load_directory(const std::string &rel) {
    if (m_mount_path.empty() && !ensure_mounted()) {
        return;
    }
    fs::path target = rel.empty() ? fs::path(m_mount_path) : (fs::path(m_mount_path) / rel);
    std::error_code ec;
    if (!fs::is_directory(target, ec)) {
        return;
    }

    std::vector<DirEntry> list;
    for (const auto &it : fs::directory_iterator(target, ec)) {
        std::string nm = it.path().filename().string();
        if (!m_show_hidden && !nm.empty() && nm[0] == '.') {
            continue;
        }
        list.push_back(make_entry(it.path(), m_mount_path));
    }

    m_cwd = rel;
    m_entries = std::move(list);
    m_location_bar->SetValue(wxString::FromUTF8("/" + m_cwd));
    if (m_search_panel->IsShown() && !m_search_ctrl->GetValue().IsEmpty()) {
        run_search_filter();
    } else {
        render_file_list();
    }
}

void ViewerFrame::run_search_filter() {
    if (m_mount_path.empty()) {
        return;
    }
    std::string needle = to_lower_str(m_search_ctrl->GetValue().ToUTF8().data());
    if (needle.empty()) {
        load_directory(m_cwd);
        return;
    }
    fs::path base = m_cwd.empty() ? fs::path(m_mount_path) : (fs::path(m_mount_path) / m_cwd);
    std::vector<DirEntry> results;
    std::error_code ec;
    if (m_search_recursive_cb->GetValue()) {
        for (const auto &it : fs::recursive_directory_iterator(base, ec)) {
            std::string nm = it.path().filename().string();
            if (!m_show_hidden && !nm.empty() && nm[0] == '.') {
                continue;
            }
            if (to_lower_str(nm).find(needle) != std::string::npos) {
                results.push_back(make_entry(it.path(), m_mount_path));
            }
        }
    } else {
        for (const auto &it : fs::directory_iterator(base, ec)) {
            std::string nm = it.path().filename().string();
            if (!m_show_hidden && !nm.empty() && nm[0] == '.') {
                continue;
            }
            if (to_lower_str(nm).find(needle) != std::string::npos) {
                results.push_back(make_entry(it.path(), m_mount_path));
            }
        }
    }
    m_entries = std::move(results);
    render_file_list();
}

void ViewerFrame::render_file_list() {
    std::sort(m_entries.begin(), m_entries.end(), [this](const DirEntry &a, const DirEntry &b) {
        if (m_dirs_first && a.is_dir != b.is_dir) {
            return a.is_dir > b.is_dir;
        }
        int cmp = 0;
        if (m_sort_col == SORT_SIZE) {
            cmp = (a.size < b.size) ? -1 : (a.size > b.size ? 1 : 0);
        } else if (m_sort_col == SORT_TYPE) {
            cmp = a.type_label.compare(b.type_label);
        } else if (m_sort_col == SORT_MTIME) {
            cmp = (a.mtime < b.mtime) ? -1 : (a.mtime > b.mtime ? 1 : 0);
        }
        if (cmp == 0) {
            cmp = to_lower_str(a.name).compare(to_lower_str(b.name));
        }
        return m_sort_asc ? (cmp < 0) : (cmp > 0);
    });

    m_file_list->Freeze();
    m_file_list->DeleteAllItems();
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const auto &e = m_entries[i];
        int img_idx = e.is_dir ? 0 : (e.is_symlink ? 2 : 1);
        long row = m_file_list->InsertItem(static_cast<long>(i), wxString::FromUTF8(e.name), img_idx);
        if (m_view_mode == VIEW_LIST) {
            m_file_list->SetItem(row, 1, e.is_dir ? "" : wxString::FromUTF8(format_bytes(e.size)));
            m_file_list->SetItem(row, 2, wxString::FromUTF8(e.type_label));
            m_file_list->SetItem(row, 3, wxString::FromUTF8(format_mtime(e.mtime)));
        }
    }
    m_file_list->Thaw();
    update_selection_status();
}

void ViewerFrame::set_view_mode(FileViewMode mode) {
    m_view_mode = mode;
    long style = (mode == VIEW_ICON) ? (wxLC_ICON | wxLC_ALIGN_TOP)
                                     : (mode == VIEW_COMPACT ? wxLC_LIST : wxLC_REPORT);
    m_file_list->SetSingleStyle(style, true);
    if (mode == VIEW_LIST) {
        m_file_list->ClearAll();
        m_file_list->InsertColumn(0, "Name", wxLIST_FORMAT_LEFT, 360);
        m_file_list->InsertColumn(1, "Size", wxLIST_FORMAT_RIGHT, 110);
        m_file_list->InsertColumn(2, "Type", wxLIST_FORMAT_LEFT, 110);
        m_file_list->InsertColumn(3, "Modified", wxLIST_FORMAT_LEFT, 165);
    }
    render_file_list();
}

void ViewerFrame::set_sort(SortColumn col) {
    if (m_sort_col == col) {
        m_sort_asc = !m_sort_asc;
    } else {
        m_sort_col = col;
        m_sort_asc = true;
    }
    render_file_list();
}

void ViewerFrame::nav_back() {
    if (m_history_pos > 0) {
        --m_history_pos;
        navigate_to(m_history[static_cast<size_t>(m_history_pos)], false);
    }
}

void ViewerFrame::nav_forward() {
    if (m_history_pos >= 0 && static_cast<size_t>(m_history_pos + 1) < m_history.size()) {
        ++m_history_pos;
        navigate_to(m_history[static_cast<size_t>(m_history_pos)], false);
    }
}

void ViewerFrame::nav_up() {
    if (m_cwd.empty()) {
        return;
    }
    fs::path parent = fs::path(m_cwd).parent_path();
    navigate_to(parent == "." ? "" : parent.string(), true);
}

void ViewerFrame::nav_home() {
    navigate_to("", true);
}

void ViewerFrame::nav_location_entered() {
    std::string raw = m_location_bar->GetValue().ToUTF8().data();
    while (!raw.empty() && raw.front() == '/') {
        raw.erase(raw.begin());
    }
    while (!raw.empty() && raw.back() == '/') {
        raw.pop_back();
    }
    fs::path target = raw.empty() ? fs::path(m_mount_path) : (fs::path(m_mount_path) / raw);
    std::error_code ec;
    if (fs::is_directory(target, ec)) {
        navigate_to(raw, true);
    } else {
        m_location_bar->SetValue(wxString::FromUTF8("/" + m_cwd));
    }
}

void ViewerFrame::update_nav_buttons() {
    m_back_btn->Enable(m_history_pos > 0);
    m_fwd_btn->Enable(m_history_pos >= 0 &&
                      static_cast<size_t>(m_history_pos + 1) < m_history.size());
    m_up_btn->Enable(!m_cwd.empty());
    m_home_btn->Enable(!m_mount_path.empty());
}

void ViewerFrame::update_selection_status() {
    auto sel = selected_entries();
    std::string txt = std::to_string(m_entries.size()) +
                      (m_entries.size() == 1 ? " item" : " items");
    if (!sel.empty()) {
        unsigned long long bytes = 0;
        for (const auto &e : sel) {
            if (!e.is_dir) {
                bytes += e.size;
            }
        }
        txt += "  (" + std::to_string(sel.size()) + " selected, " + format_bytes(bytes) + ")";
    }
    SetStatusText(wxString::FromUTF8(txt), 0);
}

std::vector<DirEntry> ViewerFrame::selected_entries() const {
    std::vector<DirEntry> out;
    long idx = m_file_list->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    while (idx != -1) {
        if (idx >= 0 && static_cast<size_t>(idx) < m_entries.size()) {
            out.push_back(m_entries[static_cast<size_t>(idx)]);
        }
        idx = m_file_list->GetNextItem(idx, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    }
    return out;
}

void ViewerFrame::open_selected() {
    auto sel = selected_entries();
    if (sel.empty()) {
        return;
    }
    const auto &first = sel[0];
    if (first.is_dir) {
        navigate_to(first.rel_path, true);
    } else {
        wxLaunchDefaultApplication(wxString::FromUTF8(first.full_path));
    }
}

void ViewerFrame::copy_selected_files() {
    auto sel = selected_entries();
    if (sel.empty()) {
        return;
    }
    if (wxTheClipboard->Open()) {
        auto *obj = new wxFileDataObject();
        for (const auto &e : sel) {
            obj->AddFile(wxString::FromUTF8(e.full_path));
        }
        wxTheClipboard->SetData(obj);
        wxTheClipboard->Close();
    }
}

void ViewerFrame::copy_selected_paths() {
    auto sel = selected_entries();
    std::string joined;
    if (sel.empty() && !m_mount_path.empty()) {
        joined = m_cwd.empty() ? m_mount_path : (fs::path(m_mount_path) / m_cwd).string();
    } else {
        for (size_t i = 0; i < sel.size(); ++i) {
            if (i > 0) {
                joined.push_back('\n');
            }
            joined += sel[i].full_path;
        }
    }
    if (!joined.empty() && wxTheClipboard->Open()) {
        wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(joined)));
        wxTheClipboard->Close();
    }
}

void ViewerFrame::toggle_search_bar(bool show) {
    m_search_panel->Show(show);
    m_search_panel->GetParent()->Layout();
    if (show) {
        m_search_ctrl->SetFocus();
    } else {
        m_search_ctrl->Clear();
        load_directory(m_cwd);
    }
}

void ViewerFrame::toggle_sidebar() {
    if (m_sidebar_visible) {
        m_sash_pos = m_splitter->GetSashPosition();
        m_splitter->Unsplit(m_dir_tree);
        m_sidebar_visible = false;
    } else {
        m_dir_tree->Show();
        m_splitter->SplitVertically(m_dir_tree, m_file_list, m_sash_pos);
        m_sidebar_visible = true;
    }
}

} // namespace dwarfs_gui
