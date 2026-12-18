#!/usr/bin/env bash
set -euo pipefail
# args: prefix bindir datadir mandir [caja_ext_dir] [nemo_ext_dir]
prefix="${1:?prefix}"
bindir="${2:?bindir}"
datadir="${3:?datadir}"
mandir="${4:?mandir}"
caja_ext_dir="${5:-}"
nemo_ext_dir="${6:-}"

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

unlink_file() {
    local p="$1"
    if [ -L "$p" ]; then
        run_priv_for "$(dirname "$p")" rm -f "$p"
        printf "Removed %s\n" "$p"
    elif [ -e "$p" ]; then
        printf "Skipped (not a symlink): %s\n" "$p"
    fi
}

pkgdocdir="$datadir/doc/dwarfs-utils"

paths=(
    "$bindir/dwarfs-fm"
    "$bindir/sqxz2dw"
    "$bindir/iso2dw"
    "$bindir/zip2dw"
    "$bindir/dwarfs-viewer"
    "$bindir/dwarfs-archiver"
    "$mandir/man1/dwarfs-fm.1"
    "$mandir/man1/dwarfs-viewer.1"
    "$mandir/man1/dwarfs-archiver.1"
    "$mandir/man1/sqxz2dw.1"
    "$mandir/man1/iso2dw.1"
    "$mandir/man1/zip2dw.1"
    "$datadir/bash-completion/completions/dwarfs-fm"
    "$datadir/mime/packages/dwarfs-utils.xml"
    "$datadir/applications/dwarfs-viewer.desktop"
    "$datadir/applications/dwarfs-archiver.desktop"
    "$pkgdocdir/LICENSE"
    "$pkgdocdir/README.md"
    "$pkgdocdir/README-zh_CN.md"
)

if [ -n "$caja_ext_dir" ]; then
    paths+=("$caja_ext_dir/caja-dwarfs.so")
fi
if [ -n "$nemo_ext_dir" ]; then
    paths+=("$nemo_ext_dir/nemo-dwarfs.so")
fi

for p in "${paths[@]}"; do
    unlink_file "$p"
done

if [ -d "$pkgdocdir" ]; then
    run_priv_for "$pkgdocdir" rmdir "$pkgdocdir" 2>/dev/null || true
fi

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

printf "Symlinks uninstalled under %s\n" "$prefix"
