/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "progress_dialog.hpp"

#include <wx/button.h>
#include <wx/gauge.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

namespace dwarfs_gui {

ProgressDialog::ProgressDialog(wxWindow *parent, const std::function<void()> &on_cancel)
    : wxDialog(parent, wxID_ANY, "DwarFS Archiver — Progress", wxDefaultPosition, wxSize(720, 480),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_on_cancel(on_cancel) {
    auto *sizer = new wxBoxSizer(wxVERTICAL);

    m_status = new wxStaticText(this, wxID_ANY, "Starting...");
    m_gauge = new wxGauge(this, wxID_ANY, 100, wxDefaultPosition, wxDefaultSize,
                          wxGA_HORIZONTAL | wxGA_SMOOTH);
    m_percent = new wxStaticText(this, wxID_ANY, "");

    auto *bar_row = new wxBoxSizer(wxHORIZONTAL);
    bar_row->Add(m_gauge, 1, wxRIGHT | wxALIGN_CENTER_VERTICAL, 8);
    bar_row->Add(m_percent, 0, wxALIGN_CENTER_VERTICAL);

    wxFont mono(9, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL);
    m_log = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                           wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    m_log->SetFont(mono);

    auto *btn_row = new wxBoxSizer(wxHORIZONTAL);
    m_cancel_btn = new wxButton(this, wxID_CANCEL, "Cancel Job");
    m_close_btn = new wxButton(this, wxID_CLOSE, "Close");
    btn_row->AddStretchSpacer(1);
    btn_row->Add(m_cancel_btn, 0, wxRIGHT, 6);
    btn_row->Add(m_close_btn, 0);

    sizer->Add(m_status, 0, wxEXPAND | wxALL, 10);
    sizer->Add(bar_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    sizer->Add(m_log, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    sizer->Add(btn_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    SetSizer(sizer);

    m_cancel_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
        if (m_on_cancel) {
            m_on_cancel();
        }
    });
    m_close_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Hide(); });
    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent &) { Hide(); });
}

void ProgressDialog::reset(const std::string &title) {
    SetTitle(wxString::FromUTF8(title));
    m_status->SetLabel("Starting...");
    m_status->SetForegroundColour(wxNullColour);
    m_percent->SetLabel("");
    m_gauge->SetValue(0);
    m_log->Clear();
    m_has_percent = false;
    m_cancel_btn->Enable(true);
}

void ProgressDialog::append_line(const std::string &line, int pct) {
    m_log->AppendText(wxString::FromUTF8(line + "\n"));
    m_status->SetLabel(wxString::FromUTF8(line));
    if (pct >= 0) {
        m_has_percent = true;
        m_gauge->SetValue(pct);
        m_percent->SetLabel(wxString::Format("%d%%", pct));
        Layout();
    }
}

void ProgressDialog::pulse_if_indeterminate() {
    if (!m_has_percent) {
        m_gauge->Pulse();
    }
}

void ProgressDialog::finish(int exit_code) {
    m_cancel_btn->Enable(false);
    if (exit_code == 0) {
        m_gauge->SetValue(100);
        m_percent->SetLabel("100%");
        m_status->SetLabel("Completed successfully (exit 0).");
        m_status->SetForegroundColour(wxColour(22, 130, 60));
    } else {
        m_status->SetLabel(wxString::Format("Failed (exit %d).", exit_code));
        m_status->SetForegroundColour(wxColour(190, 35, 35));
    }
    m_status->Refresh();
    Layout();
}

} // namespace dwarfs_gui
