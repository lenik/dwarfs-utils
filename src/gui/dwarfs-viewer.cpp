/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "config.h"
#include "viewer_frame.hpp"

#include <bas/locale/i18n.h>
extern "C" {
#include <bas/proc/env.h>
}

#include <wx/app.h>

#include <cstdio>
#include <cstring>
#include <string>

class DwarfsViewerApp : public wxApp {
  public:
    bool OnInit() override {
        std::string image;
        int tab = 0; // Default: Content Browser (auto-mounted)
        bool end_of_opts = false;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i].ToUTF8().data();
            if (!end_of_opts) {
                if (arg == "--") {
                    end_of_opts = true;
                    continue;
                }
                if (arg == "--tab" && i + 1 < argc) {
                    tab = parse_tab(argv[++i].ToUTF8().data());
                    continue;
                }
                if (arg.rfind("--tab=", 0) == 0) {
                    tab = parse_tab(arg.substr(6));
                    continue;
                }
                if (!arg.empty() && arg[0] == '-') {
                    continue;
                }
            }
            if (!arg.empty()) {
                image = arg;
            }
        }

        auto *frame = new dwarfs_gui::ViewerFrame(image, tab);
        frame->Show(true);
        return true;
    }

  private:
    static int parse_tab(const std::string &t) {
        if (t == "metadata") {
            return 1;
        }
        if (t == "integrity" || t == "fsck") {
            return 2;
        }
        return 0; // content / navigator / browse
    }
};

wxIMPLEMENT_APP_NO_MAIN(DwarfsViewerApp);

int main(int argc, char **argv) {
    init_i18n(LOCALEDIR);
    (void)self_exe();
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--") == 0) {
            break;
        }
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            std::printf("Usage: dwarfs-viewer [--tab content|metadata|integrity] [IMAGE]\n");
            return 0;
        }
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("dwarfs-viewer %s\n", PROJECT_VERSION);
            return 0;
        }
    }
    return wxEntry(argc, argv);
}
