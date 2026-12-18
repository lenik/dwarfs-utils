/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "config.h"
#include "viewer_frame.hpp"

#include <wx/app.h>

#include <cstdio>
#include <string>

class DwarfsViewerApp : public wxApp {
  public:
    bool OnInit() override {
        std::string image;
        int tab = 0;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i].ToUTF8().data();
            if (arg == "-h" || arg == "--help") {
                std::printf("Usage: dwarfs-viewer [--tab metadata|content|integrity] [IMAGE]\n");
                return false;
            }
            if (arg == "--version") {
                std::printf("dwarfs-viewer %s\n", PROJECT_VERSION);
                return false;
            }
            if (arg == "--tab" && i + 1 < argc) {
                tab = parse_tab(argv[++i].ToUTF8().data());
                continue;
            }
            if (arg.rfind("--tab=", 0) == 0) {
                tab = parse_tab(arg.substr(6));
                continue;
            }
            if (!arg.empty() && arg[0] != '-') {
                image = arg;
            }
        }

        auto *frame = new dwarfs_gui::ViewerFrame(image, tab);
        frame->Show(true);
        return true;
    }

  private:
    static int parse_tab(const std::string &t) {
        if (t == "content" || t == "navigator") {
            return 1;
        }
        if (t == "integrity" || t == "fsck") {
            return 2;
        }
        return 0;
    }
};

wxIMPLEMENT_APP(DwarfsViewerApp);
