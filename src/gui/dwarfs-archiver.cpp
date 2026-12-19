/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "archiver_frame.hpp"
#include "config.h"

#include <bas/locale/i18n.h>
extern "C" {
#include <bas/proc/env.h>
}

#include <wx/app.h>

#include <cstdio>
#include <cstring>
#include <string>

class DwarfsArchiverApp : public wxApp {
  public:
    bool OnInit() override {
        dwarfs_gui::ArchiverLaunchOptions opts;
        bool end_of_opts = false;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i].ToUTF8().data();
            if (!end_of_opts) {
                if (arg == "--") {
                    end_of_opts = true;
                    continue;
                }
                if (arg == "--auto-start") {
                    opts.auto_start = true;
                    continue;
                }
                if (arg == "--keep-open") {
                    opts.keep_open = true;
                    continue;
                }
                if (arg == "--open-folder") {
                    opts.open_folder_override = true;
                    opts.open_folder_value = true;
                    continue;
                }
                if (arg == "--no-open-folder") {
                    opts.open_folder_override = true;
                    opts.open_folder_value = false;
                    continue;
                }
                if ((arg == "-o" || arg == "--out") && i + 1 < argc) {
                    opts.output = argv[++i].ToUTF8().data();
                    continue;
                }
                if (arg.rfind("--out=", 0) == 0) {
                    opts.output = arg.substr(6);
                    continue;
                }
                if (arg == "--mode" && i + 1 < argc) {
                    opts.mode = parse_mode(argv[++i].ToUTF8().data());
                    continue;
                }
                if (arg.rfind("--mode=", 0) == 0) {
                    opts.mode = parse_mode(arg.substr(7));
                    continue;
                }
                if (!arg.empty() && arg[0] == '-') {
                    continue;
                }
            }
            if (!arg.empty()) {
                opts.sources.push_back(arg);
            }
        }

        opts.exit_code_out = &m_exit_code;
        auto *frame = new dwarfs_gui::ArchiverFrame(opts);
        frame->Show(true);
        return true;
    }

    int OnRun() override {
        int rc = wxApp::OnRun();
        if (rc != 0) {
            return rc;
        }
        return m_exit_code;
    }

  private:
    static dwarfs_gui::ArchiverMode parse_mode(const std::string &m) {
        if (m == "unarchive") {
            return dwarfs_gui::MODE_UNARCHIVE;
        }
        if (m == "convert") {
            return dwarfs_gui::MODE_CONVERT;
        }
        return dwarfs_gui::MODE_ARCHIVE;
    }

    int m_exit_code = 0;
};

wxIMPLEMENT_APP_NO_MAIN(DwarfsArchiverApp);

int main(int argc, char **argv) {
    init_i18n(LOCALEDIR);
    (void)self_exe();
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--") == 0) {
            break;
        }
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            std::printf("Usage: dwarfs-archiver [--mode archive|unarchive|convert] "
                        "[-o|--out PATH] [--auto-start] [--keep-open] "
                        "[--open-folder|--no-open-folder] [PATH...]\n");
            return 0;
        }
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("dwarfs-archiver %s\n", PROJECT_VERSION);
            return 0;
        }
    }
    return wxEntry(argc, argv);
}
