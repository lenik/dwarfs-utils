/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "output_dialog.hpp"

#include <wx/button.h>
#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

namespace dwarfs_gui {

OutputDialog::OutputDialog(wxWindow *parent, const std::string &title)
    : wxDialog(parent, wxID_ANY, wxString::FromUTF8(title), wxDefaultPosition, wxSize(780, 500),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX) {
    auto *sizer = new wxBoxSizer(wxVERTICAL);

    auto *legend = new wxBoxSizer(wxHORIZONTAL);
    auto *lbl_out = new wxStaticText(this, wxID_ANY, "stdout");
    lbl_out->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
    auto *lbl_sep = new wxStaticText(this, wxID_ANY, "  |  ");
    auto *lbl_err = new wxStaticText(this, wxID_ANY, "stderr");
    lbl_err->SetForegroundColour(wxColour(185, 30, 30));
    auto *lbl_sep2 = new wxStaticText(this, wxID_ANY, "  |  ");
    auto *lbl_info = new wxStaticText(this, wxID_ANY, "command");
    lbl_info->SetForegroundColour(wxColour(25, 95, 180));
    legend->Add(lbl_out, 0, wxALIGN_CENTER_VERTICAL);
    legend->Add(lbl_sep, 0, wxALIGN_CENTER_VERTICAL);
    legend->Add(lbl_err, 0, wxALIGN_CENTER_VERTICAL);
    legend->Add(lbl_sep2, 0, wxALIGN_CENTER_VERTICAL);
    legend->Add(lbl_info, 0, wxALIGN_CENTER_VERTICAL);

    wxFont mono(9, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL);
    m_log = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                           wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 | wxTE_DONTWRAP);
    m_log->SetFont(mono);

    auto *btn_row = new wxBoxSizer(wxHORIZONTAL);
    auto *copy_btn = new wxButton(this, wxID_COPY, "Copy All");
    auto *clear_btn = new wxButton(this, wxID_CLEAR, "Clear");
    auto *close_btn = new wxButton(this, wxID_CLOSE, "Close");
    btn_row->Add(copy_btn, 0, wxRIGHT, 6);
    btn_row->Add(clear_btn, 0);
    btn_row->AddStretchSpacer(1);
    btn_row->Add(close_btn, 0);

    sizer->Add(legend, 0, wxLEFT | wxRIGHT | wxTOP, 8);
    sizer->Add(m_log, 1, wxEXPAND | wxALL, 8);
    sizer->Add(btn_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    SetSizer(sizer);

    copy_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
        if (wxTheClipboard->Open()) {
            wxTheClipboard->SetData(new wxTextDataObject(m_log->GetValue()));
            wxTheClipboard->Close();
        }
    });
    clear_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { m_log->Clear(); });
    close_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Hide(); });
    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent &) { Hide(); });
}

void OutputDialog::clear_log() {
    m_log->Clear();
}

void OutputDialog::append_line(StreamChannel channel, const std::string &line) {
    wxColour color = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT);
    if (channel == StreamChannel::Stderr) {
        color = wxColour(185, 30, 30);
    } else if (channel == StreamChannel::Info) {
        color = wxColour(25, 95, 180);
    }
    m_log->SetDefaultStyle(wxTextAttr(color));
    m_log->AppendText(wxString::FromUTF8(line + "\n"));
}

} // namespace dwarfs_gui
