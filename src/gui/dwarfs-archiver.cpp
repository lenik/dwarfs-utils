/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "archiver_frame.hpp"
#include "config.h"

#include <wx/app.h>

#include <cstdio>
#include <string>
#include <vector>

class DwarfsArchiverApp : public wxApp {
  public:
    bool OnInit() override {
        dwarfs_gui::ArchiverMode mode = dwarfs_gui::MODE_ARCHIVE;
        bool auto_start = false;
        std::vector<std::string> sources;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i].ToUTF8().data();
            if (arg == "-h" || arg == "--help") {
                std::printf("Usage: dwarfs-archiver [--mode archive|unarchive|convert] "
                            "[--auto-start] [PATH...]\n");
                return false;
            }
            if (arg == "--version") {
                std::printf("dwarfs-archiver %s\n", PROJECT_VERSION);
                return false;
            }
            if (arg == "--auto-start") {
                auto_start = true;
                continue;
            }
            if (arg == "--mode" && i + 1 < argc) {
                mode = parse_mode(argv[++i].ToUTF8().data());
                continue;
            }
            if (arg.rfind("--mode=", 0) == 0) {
                mode = parse_mode(arg.substr(7));
                continue;
            }
            if (!arg.empty() && arg[0] != '-') {
                sources.push_back(arg);
            }
        }

        auto *frame = new dwarfs_gui::ArchiverFrame(mode, sources, auto_start);
        frame->Show(true);
        return true;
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
};

wxIMPLEMENT_APP(DwarfsArchiverApp);
