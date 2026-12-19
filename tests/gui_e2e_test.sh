#!/usr/bin/env bash
set -euo pipefail

BUILD_DIR="${1:?usage: gui_e2e_test.sh BUILD_DIR SOURCE_DIR}"
SOURCE_DIR="${2:?usage: gui_e2e_test.sh BUILD_DIR SOURCE_DIR}"

VIEWER="$BUILD_DIR/dwarfs-viewer"
ARCHIVER="$BUILD_DIR/dwarfs-archiver"
FM="$BUILD_DIR/dwarfs-fm"

for bin in "$VIEWER" "$ARCHIVER" "$FM"; do
    if [ ! -x "$bin" ]; then
        echo "Missing binary: $bin" >&2
        exit 1
    fi
done

# 1. Headless CLI tests (must work with DISPLAY unset and exit 0)
assert_stdout_contains() {
    local needle="$1"
    shift
    local out
    out=$("$@")
    if ! printf '%s\n' "$out" | grep -q -- "$needle"; then
        echo "Expected '$needle' in output of: $*" >&2
        exit 1
    fi
}

assert_stdout_contains '^dwarfs-viewer ' env -u DISPLAY "$VIEWER" --version
assert_stdout_contains 'Usage: dwarfs-viewer' env -u DISPLAY "$VIEWER" --help
assert_stdout_contains '^dwarfs-archiver ' env -u DISPLAY "$ARCHIVER" --version
assert_stdout_contains 'Usage: dwarfs-archiver' env -u DISPLAY "$ARCHIVER" --help
assert_stdout_contains '^dwarfs-fm ' env -u DISPLAY "$FM" --version
assert_stdout_contains '--out' env -u DISPLAY "$SOURCE_DIR/scripts/sqxz2dw" --help
assert_stdout_contains '--out' env -u DISPLAY "$SOURCE_DIR/scripts/iso2dw" --help
assert_stdout_contains '--out' env -u DISPLAY "$SOURCE_DIR/scripts/zip2dw" --help

# Skip GUI / FUSE E2E cleanly (Meson skip code 77) if runtime deps are missing
for req in xvfb-run mkdwarfs dwarfsck dwarfsextract; do
    if ! command -v "$req" >/dev/null 2>&1; then
        echo "Skipping GUI E2E test: missing $req" >&2
        exit 77
    fi
done

TMP=$(mktemp -d /tmp/dwarfs-gui-e2e-XXXXXX)
export PATH="$BUILD_DIR:$SOURCE_DIR/scripts:$PATH"

cleanup() {
    for mp in "$TMP/view_img" "$TMP/fm_img"; do
        if grep -q " $mp " /proc/mounts 2>/dev/null; then
            fusermount3 -u "$mp" 2>/dev/null || fusermount -u "$mp" 2>/dev/null || true
        fi
    done
    rm -rf "$TMP"
}
trap cleanup EXIT

# Prepare test fixture tree
mkdir -p "$TMP/sample_dir/sub"
printf 'hello dwarfs alpha\n' > "$TMP/sample_dir/alpha.txt"
printf 'hello dwarfs beta\n' > "$TMP/sample_dir/beta.txt"
printf 'nested file content 12345\n' > "$TMP/sample_dir/sub/nested.txt"

xvfb-run -a -s "-screen 0 1280x800x24" env GTK_USE_PORTAL=0 bash -euo pipefail -s "$TMP" "$VIEWER" "$ARCHIVER" "$FM" "$SOURCE_DIR" <<'EOF'
TMP="$1"
VIEWER="$2"
ARCHIVER="$3"
FM="$4"
SOURCE_DIR="$5"

wait_for_window() {
    local pattern="$1"
    local tries="${2:-40}"
    local i
    for ((i = 0; i < tries; i++)); do
        if xdotool search --onlyvisible --name "$pattern" >/dev/null 2>&1; then
            return 0
        fi
        sleep 0.15
    done
    echo "Timed out waiting for window matching: $pattern" >&2
    return 1
}

wait_for_mount() {
    local mp="$1"
    local tries="${2:-40}"
    local i
    for ((i = 0; i < tries; i++)); do
        if grep -q " $mp " /proc/mounts 2>/dev/null; then
            return 0
        fi
        sleep 0.15
    done
    return 1
}

# 2. dwarfs-archiver: Archive single folder with default <dir>.dwarfs output (auto-exits on done)
"$ARCHIVER" --mode archive --auto-start --no-open-folder "$TMP/sample_dir"
test -s "$TMP/sample_dir.dwarfs"
dwarfsck -i "$TMP/sample_dir.dwarfs" --check-integrity >/dev/null

# 3. dwarfs-archiver: Archive multi-file selection (--input-list) with explicit -o (auto-exits)
"$ARCHIVER" --mode archive -o "$TMP/multi.dwarfs" --auto-start --no-open-folder \
    "$TMP/sample_dir/alpha.txt" "$TMP/sample_dir/beta.txt"
test -s "$TMP/multi.dwarfs"
dwarfsck -i "$TMP/multi.dwarfs" --check-integrity >/dev/null
mkdir -p "$TMP/multi_out"
dwarfsextract -i "$TMP/multi.dwarfs" -o "$TMP/multi_out" >/dev/null 2>&1
cmp -s "$TMP/sample_dir/alpha.txt" "$TMP/multi_out/alpha.txt"
cmp -s "$TMP/sample_dir/beta.txt" "$TMP/multi_out/beta.txt"
test ! -e "$TMP/multi_out/sub"

# 4. dwarfs-archiver: Unarchive mode (auto-starts & auto-exits)
"$ARCHIVER" --mode unarchive -o "$TMP/extracted" --auto-start --no-open-folder "$TMP/sample_dir.dwarfs"
cmp -s "$TMP/sample_dir/alpha.txt" "$TMP/extracted/alpha.txt"
cmp -s "$TMP/sample_dir/sub/nested.txt" "$TMP/extracted/sub/nested.txt"

# 5. dwarfs-archiver: Convert mode (.tar.gz and .zip)
tar -czf "$TMP/sample.tar.gz" -C "$TMP" sample_dir
"$ARCHIVER" --mode convert -o "$TMP/from_tar.dwarfs" --auto-start --no-open-folder \
    "$TMP/sample.tar.gz"
test -s "$TMP/from_tar.dwarfs"
dwarfsck -i "$TMP/from_tar.dwarfs" --check-integrity >/dev/null
mkdir -p "$TMP/tar_out"
dwarfsextract -i "$TMP/from_tar.dwarfs" -o "$TMP/tar_out" >/dev/null 2>&1
cmp -s "$TMP/sample_dir/sub/nested.txt" "$TMP/tar_out/sub/nested.txt"

if command -v zip >/dev/null 2>&1; then
    (cd "$TMP" && zip -qr "$TMP/sample.zip" sample_dir)
    "$ARCHIVER" --mode convert -o "$TMP/from_zip.dwarfs" --auto-start --no-open-folder \
        "$TMP/sample.zip"
    test -s "$TMP/from_zip.dwarfs"
    dwarfsck -i "$TMP/from_zip.dwarfs" --check-integrity >/dev/null

    # Converter CLI E2E: zip2dw -o
    "$SOURCE_DIR/scripts/zip2dw" -o "$TMP/cli_zip.dwarfs" "$TMP/sample.zip" >/dev/null
    test -s "$TMP/cli_zip.dwarfs"
    dwarfsck -i "$TMP/cli_zip.dwarfs" --check-integrity >/dev/null

    # Guard: -o with multiple inputs must fail
    if "$SOURCE_DIR/scripts/zip2dw" -o "$TMP/bad.dwarfs" "$TMP/sample.zip" "$TMP/sample.tar.gz" >/dev/null 2>&1; then
        echo "Expected zip2dw -o with multiple inputs to fail" >&2
        exit 1
    fi
fi

if command -v mksquashfs >/dev/null 2>&1 && command -v unsquashfs >/dev/null 2>&1; then
    mksquashfs "$TMP/sample_dir" "$TMP/sample.sqfs" -noappend -quiet >/dev/null 2>&1
    "$ARCHIVER" --mode convert -o "$TMP/from_sqfs.dwarfs" --auto-start --no-open-folder \
        "$TMP/sample.sqfs"
    test -s "$TMP/from_sqfs.dwarfs"
    dwarfsck -i "$TMP/from_sqfs.dwarfs" --check-integrity >/dev/null

    if "$SOURCE_DIR/scripts/sqxz2dw" -o "$TMP/bad.dwarfs" "$TMP/sample.sqfs" "$TMP/sample.sqfs" >/dev/null 2>&1; then
        echo "Expected sqxz2dw -o with multiple inputs to fail" >&2
        exit 1
    fi
fi

# 6. Interactive GUI E2E: Archiver with --keep-open stays open after completion
if command -v xdotool >/dev/null 2>&1; then
    "$ARCHIVER" --mode archive --auto-start --no-open-folder --keep-open \
        -o "$TMP/keep_open.dwarfs" "$TMP/sample_dir" &
    arch_pid=$!
    wait_for_window "DwarFS Archiver"
    for _ in $(seq 1 40); do
        if [ -s "$TMP/keep_open.dwarfs" ]; then
            break
        fi
        sleep 0.15
    done
    test -s "$TMP/keep_open.dwarfs"
    sleep 0.4
    if ! kill -0 "$arch_pid" 2>/dev/null; then
        echo "Archiver exited even though --keep-open was passed" >&2
        exit 1
    fi
    kill "$arch_pid" 2>/dev/null || true
    wait "$arch_pid" 2>/dev/null || true

    # 7. Interactive GUI E2E: dwarfs-viewer auto-mounts on open, switches Icon/List/Compact,
    #    and auto-unmounts on exit
    cp "$TMP/sample_dir.dwarfs" "$TMP/view_img.dwarfs"
    "$VIEWER" "$TMP/view_img.dwarfs" &
    view_pid=$!
    wait_for_window "DwarFS Viewer - view_img.dwarfs"

    if command -v dwarfs >/dev/null 2>&1 && [ -c /dev/fuse ] && [ -r /dev/fuse ] && [ -w /dev/fuse ]; then
        if wait_for_mount "$TMP/view_img" 40; then
            cmp -s "$TMP/sample_dir/alpha.txt" "$TMP/view_img/alpha.txt"
            cmp -s "$TMP/sample_dir/sub/nested.txt" "$TMP/view_img/sub/nested.txt"
        else
            echo "FUSE mount did not auto-mount when opening dwarfs-viewer" >&2
            kill "$view_pid" 2>/dev/null || true
            wait "$view_pid" 2>/dev/null || true
            exit 1
        fi
    fi

    wid=$(xdotool search --onlyvisible --name "DwarFS Viewer - view_img.dwarfs" | awk 'NR==1{print}')
    xdotool windowfocus --sync "$wid" 2>/dev/null || true
    # Exercise Icon (Ctrl+1), List (Ctrl+2), Compact (Ctrl+3), and Quit (Ctrl+Q)
    xdotool key ctrl+1
    sleep 0.15
    xdotool key ctrl+2
    sleep 0.15
    xdotool key ctrl+3
    sleep 0.15
    xdotool key ctrl+q
    for _ in $(seq 1 30); do
        if ! kill -0 "$view_pid" 2>/dev/null; then
            break
        fi
        sleep 0.1
    done
    if kill -0 "$view_pid" 2>/dev/null; then
        kill "$view_pid" 2>/dev/null || true
    fi
    wait "$view_pid" 2>/dev/null || true

    # Verify auto-unmount happened on exit
    if grep -q " $TMP/view_img " /proc/mounts 2>/dev/null; then
        echo "dwarfs-viewer did not auto-unmount $TMP/view_img on exit" >&2
        exit 1
    fi
    test ! -d "$TMP/view_img"

    # 8. dwarfs-viewer launched directly with --tab integrity
    "$VIEWER" --tab integrity "$TMP/view_img.dwarfs" &
    int_pid=$!
    wait_for_window "DwarFS Viewer - view_img.dwarfs"
    sleep 0.8
    wid=$(xdotool search --onlyvisible --name "DwarFS Viewer - view_img.dwarfs" | awk 'NR==1{print}')
    xdotool windowfocus --sync "$wid" 2>/dev/null || true
    xdotool key ctrl+q
    for _ in $(seq 1 20); do
        if ! kill -0 "$int_pid" 2>/dev/null; then
            break
        fi
        sleep 0.1
    done
    if kill -0 "$int_pid" 2>/dev/null; then
        kill "$int_pid" 2>/dev/null || true
    fi
    wait "$int_pid" 2>/dev/null || true
fi

# 9. dwarfs-fm mount / unmount E2E (unmount via mount directory path)
if command -v dwarfs >/dev/null 2>&1 && [ -c /dev/fuse ] && [ -r /dev/fuse ] && [ -w /dev/fuse ]; then
    cp "$TMP/sample_dir.dwarfs" "$TMP/fm_img.dwarfs"
    "$FM" mount "$TMP/fm_img.dwarfs"
    wait_for_mount "$TMP/fm_img" 40
    cmp -s "$TMP/sample_dir/alpha.txt" "$TMP/fm_img/alpha.txt"
    "$FM" unmount "$TMP/fm_img"
    test ! -d "$TMP/fm_img"
fi

echo "GUI and converter E2E tests passed."
EOF
