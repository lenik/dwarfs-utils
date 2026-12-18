/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "gui/process.hpp"

#include <iostream>
#include <string>

static int failures = 0;

static void expect_eq(const char *name, const std::string &got, const std::string &want) {
    if (got != want) {
        std::cerr << "FAIL " << name << ": got [" << got << "] want [" << want << "]\n";
        ++failures;
    }
}

int main() {
    expect_eq("strip_ansi", dwarfs_gui::strip_ansi("\x1b[32mhello\x1b[0m\rworld"), "helloworld");
    expect_eq("strip_tar_gz", dwarfs_gui::strip_archive_ext("/tmp/foo.tar.gz"), "/tmp/foo");
    expect_eq("strip_zip", dwarfs_gui::strip_archive_ext("/tmp/foo.zip"), "/tmp/foo");
    expect_eq("format_bytes_b", dwarfs_gui::format_bytes(512), "512 B");
    expect_eq("format_bytes_kib", dwarfs_gui::format_bytes(2048), "2.0 KiB");

    std::string pj = dwarfs_gui::pretty_json(R"({"a":1,"b":[2,3]})");
    if (pj.find('\n') == std::string::npos || pj.find("\"a\": 1") == std::string::npos) {
        std::cerr << "FAIL pretty_json: got [" << pj << "]\n";
        ++failures;
    }

    if (failures > 0) {
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
