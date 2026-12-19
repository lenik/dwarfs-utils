#!/usr/bin/env bash
set -euo pipefail
prefix="${1:?prefix}"
bindir="${2:?bindir}"
datadir="${3:?datadir}"
mandir="${4:?mandir}"
build_root="${5:?build_root}"
source_root="${6:?source_root}"
caja_ext_dir="${7:-}"
nemo_ext_dir="${8:-}"

run_priv_for() {
    local target="$1"
    shift
    local check="$target"
    while [ ! -e "$check" ] && [ "$check" != "/" ]; do
        check=$(dirname "$check")
    done
    if [ "${EUID:-$(id -u)}" -eq 0 ] || { [ -w "$check" ] && [ -O "$check" ]; }; then
        "$@"
    else
        sudo "$@"
    fi
}

link_file() {
    local src="$1"
    local dst="$2"
    if [ ! -e "$src" ]; then
        printf "Skipped (missing): %s\n" "$src"
        return 0
    fi
    local dir
    dir=$(dirname "$dst")
    run_priv_for "$dir" mkdir -p "$dir"
    run_priv_for "$dir" ln -sfn "$src" "$dst"
    printf "Linked %s -> %s\n" "$dst" "$src"
}

# CLI & man pages
link_file "$build_root/dwarfs-fm" "$bindir/dwarfs-fm"
link_file "$build_root/dwarfs-fm.1" "$mandir/man1/dwarfs-fm.1"
for tool in sqxz2dw iso2dw zip2dw; do
    link_file "$source_root/scripts/$tool" "$bindir/$tool"
    link_file "$build_root/$tool.1" "$mandir/man1/$tool.1"
done

# GUI apps (native wxWidgets binaries) & man pages
link_file "$build_root/dwarfs-viewer" "$bindir/dwarfs-viewer"
link_file "$build_root/dwarfs-viewer.1" "$mandir/man1/dwarfs-viewer.1"
link_file "$build_root/dwarfs-archiver" "$bindir/dwarfs-archiver"
link_file "$build_root/dwarfs-archiver.1" "$mandir/man1/dwarfs-archiver.1"

# File-manager plugins
if [ -n "$caja_ext_dir" ]; then
    link_file "$build_root/caja-dwarfs.so" "$caja_ext_dir/caja-dwarfs.so"
fi
if [ -n "$nemo_ext_dir" ]; then
    link_file "$build_root/nemo-dwarfs.so" "$nemo_ext_dir/nemo-dwarfs.so"
fi

# Shell completion, MIME type, desktop entries
link_file "$source_root/dwarfs-fm.bash" "$datadir/bash-completion/completions/dwarfs-fm"
link_file "$source_root/data/mime/dwarfs-utils.xml" "$datadir/mime/packages/dwarfs-utils.xml"
link_file "$source_root/data/applications/dwarfs-viewer.desktop" "$datadir/applications/dwarfs-viewer.desktop"
link_file "$source_root/data/applications/dwarfs-archiver.desktop" "$datadir/applications/dwarfs-archiver.desktop"

# Docs
pkgdocdir="$datadir/doc/dwarfs-utils"
link_file "$source_root/LICENSE" "$pkgdocdir/LICENSE"
link_file "$source_root/README.md" "$pkgdocdir/README.md"
link_file "$source_root/README-zh_CN.md" "$pkgdocdir/README-zh_CN.md"

# Refresh desktop/MIME caches when available
if command -v update-mime-database >/dev/null 2>&1 && [ -d "$datadir/mime" ]; then
    mime_check="$datadir/mime"
    [ -e "$datadir/mime/mime.cache" ] && mime_check="$datadir/mime/mime.cache"
    run_priv_for "$mime_check" update-mime-database "$datadir/mime" || true
fi
if command -v update-desktop-database >/dev/null 2>&1 && [ -d "$datadir/applications" ]; then
    desktop_check="$datadir/applications"
    [ -e "$datadir/applications/mimeinfo.cache" ] && desktop_check="$datadir/applications/mimeinfo.cache"
    run_priv_for "$desktop_check" update-desktop-database "$datadir/applications" || true
fi
if command -v xdg-mime >/dev/null 2>&1; then
    xdg-mime default dwarfs-viewer.desktop application/x-dwarfs-image || true
fi

printf "Symlinks installed under %s\n" "$prefix"
