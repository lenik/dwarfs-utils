/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "gui/process.hpp"

#include <cassert>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace dwarfs_gui;

int main() {
    assert(strip_ansi("\x1b[32mhello\x1b[0m\r") == "hello");
    assert(strip_ansi("plain text") == "plain text");

    std::string pj = pretty_json("{\"a\":1,\"b\":[2,3],\"c\":{}}");
    assert(pj.find("\"a\": 1") != std::string::npos);
    assert(pj.find("\n  \"b\": [\n") != std::string::npos);
    assert(pj.find("\"c\": {}") != std::string::npos);

    assert(format_bytes(0) == "0 B");
    assert(format_bytes(512) == "512 B");
    assert(format_bytes(1536) == "1.5 KiB");
    assert(format_bytes(1024ULL * 1024ULL) == "1.0 MiB");

    assert(strip_archive_ext("/tmp/foo.tar.gz") == "/tmp/foo");
    assert(strip_archive_ext("/tmp/foo.zip") == "/tmp/foo");
    assert(strip_archive_ext("/tmp/dir.with.dot/noext") == "/tmp/dir.with.dot/noext");

    std::string out, err;
    int rc = run_capture({"sh", "-c", "printf 'out1\\n'; printf 'err1\\n' >&2"}, out, err);
    assert(rc == 0);
    assert(out == "out1\n");
    assert(err == "err1\n");

    std::vector<std::pair<StreamChannel, std::string>> mux_lines;
    rc = run_streaming_muxed(
        {"sh", "-c", "printf 'hello-out\\n'; printf 'hello-err\\n' >&2; exit 0"},
        [&](StreamChannel ch, const std::string &l) { mux_lines.emplace_back(ch, l); });
    assert(rc == 0);
    bool saw_out = false, saw_err = false;
    for (const auto &p : mux_lines) {
        if (p.first == StreamChannel::Stdout && p.second == "hello-out") {
            saw_out = true;
        }
        if (p.first == StreamChannel::Stderr && p.second == "hello-err") {
            saw_err = true;
        }
    }
    assert(saw_out && saw_err);

    std::puts("ok");
    return 0;
}
