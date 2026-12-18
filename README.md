# dwarfs-utils

Desktop suite for [DwarFS](https://github.com/mhx/dwarfs) filesystem images:
native wxWidgets Viewer and Archiver GUIs, file-manager plugins, and CLI
conversion tools.

## Components

| Package / binary | Role |
|------------------|------|
| `dwarfs-fm` | CLI helper: open / archive / unarchive / check / convert / mount / unmount |
| `dwarfs-viewer` | Native wxWidgets GUI — metadata, content navigator (FUSE), integrity |
| `dwarfs-archiver` | Native wxWidgets GUI — create, extract, convert; progress dialog; optional open Viewer when done |
| `sqxz2dw` | CLI converter: SquashFS (`.sqfs`, `.sqxz`, `.squashfs`) → `.dwarfs` |
| `iso2dw` | CLI converter: ISO9660/UDF (`.iso`) → `.dwarfs` |
| `zip2dw` | CLI converter: archives (`.zip`, `.7z`, `.rar`, `.tar*`, `.tgz`, …) → `.dwarfs` |
| `caja-dwarfs` | Caja **DwarFS** context submenu |
| `nemo-dwarfs` | Nemo **DwarFS** context submenu |

### Context menu (DwarFS submenu)

- **Open** — default for `.dw` / `.dwfs` / `.dwarfs`
- **Archive** / **Unarchive** / **Check integrity**
- **Convert to DwarFS** — other archives (zip, rar, 7z, tar, squashfs, iso, …)
- **Mount** — FUSE mount at sibling directory (strip image suffix)
- **Unmount** — works on the image or the sibling/mount directory

Mount rule: `archive.dwarfs` → `./archive` next to the file.

## Build

All components (CLI, native wxWidgets GUIs, Caja/Nemo plugins, and man pages)
build with a single Meson pass:

```bash
sudo apt install meson ninja-build gcc g++ pkg-config asciidoctor \
  libbas-c-dev libwxgtk3.2-dev libcaja-extension-dev libnemo-extension-dev libgtk-3-dev
meson setup build
ninja -C build
meson test -C build
```

## Runtime dependencies

- DwarFS tools: `mkdwarfs`, `dwarfs`, `dwarfsck`, `dwarfsextract`
- `fuse3` / `fusermount3`
- Convert: `7z`, `tar`, `unrar`, and/or `unsquashfs` (recommended)

## License

Copyright (C) 2026 Lenik \<dwarfs-utils@bodz.net\>

Licensed under **AGPL-3.0-or-later**.  
See `LICENSE` for the full text and supplemental project terms (including the anti-AI restriction).
