# Product Requirements Document (PRD): `dwarfs-utils`

- **Version**: 0.2.0
- **Status**: Active
- **License**: AGPL-3.0-or-later (with project supplemental terms in `LICENSE`)
- **Platform**: Linux desktop (GTK3 / X11 / Wayland via XWayland, Debian/Ubuntu & RPM distributions)

---

## 1. Overview & Goals

`dwarfs-utils` is a lightweight native Linux desktop suite for [DwarFS](https://github.com/mhx/dwarfs) read-only compressed filesystem images (`.dwarfs`, `.dwfs`, `.dw`). While upstream DwarFS ships powerful CLI tools (`mkdwarfs`, `dwarfs`, `dwarfsck`, `dwarfsextract`), desktop users lack integrated file-manager right-click (RMB) workflows, a fast native image viewer/browser, a visual archiver/converter with progress feedback, and batch CLI converters for existing SquashFS/ISO/archive formats.

### Product Goals
1. **Zero-friction desktop workflows**: Double-click or right-click any folder, DwarFS image, mounted DwarFS directory, or third-party archive in Nemo or Caja to inspect, mount/unmount, archive, extract, verify, or convert.
2. **Fast, native, low-footprint GUIs**: Native C++17 / wxWidgets 3.2 (GTK3) applications with fast startup, zero WebView/Electron/Tauri runtime bloat, and clean single-pass Meson builds.
3. **Predictable sibling mount convention**: Mounting `foo.dwarfs` always creates/uses sibling directory `./foo` (stripping `.dwarfs`, `.dwfs`, or `.dw`), and unmounting works symmetrically on either the image file or the mount directory, cleaning up the empty directory on unmount.
4. **Scriptable CLI companions**: Batch-friendly converters (`sqxz2dw`, `iso2dw`, `zip2dw`) and `dwarfs-fm` dispatcher with man pages and shell completion.

### Non-Goals
- Re-implementing DwarFS compression or FUSE kernel logic (all filesystem operations delegate to upstream `mkdwarfs`, `dwarfs`, `dwarfsck`, `dwarfsextract`, and `fusermount3`).
- In-place read-write editing of DwarFS images (DwarFS is immutable by design).
- Windows / macOS desktop support (Linux FUSE + GTK3/Nemo/Caja target).

---

## 2. Target Users & Primary Use Cases

| Persona | Primary Needs |
|---------|---------------|
| **Linux Desktop User** | Double-click `.dwarfs` files to inspect contents, RMB a folder in Nemo/Caja to archive it with visual progress, RMB an image to mount/unmount or extract. |
| **Archivist / Power User** | Batch-convert `.sqfs`/`.sqxz`, `.iso`, `.zip`/`.7z`/`.rar`/`.tar.*` collections into `.dwarfs` with custom output paths (`-o`) and UID/GID remapping (`-m`). |
| **System Administrator** | Verify image integrity (`dwarfsck --check-integrity`), inspect JSON metadata summaries, mount/unmount from scripts via `dwarfs-fm`. |

---

## 3. System Architecture

```text
+--------------------+   +--------------------+
|   Nemo Extension   |   |   Caja Extension   |
|  (nemo-dwarfs.so)  |   |  (caja-dwarfs.so)  |
+---------+----------+   +---------+----------+
          |  spawns                 |  spawns
          +-----------+-------------+
                      v
            +-------------------+
            |     dwarfs-fm     |   (C99 CLI dispatcher + sibling mount helper)
            +---+-----------+---+
                |           |
       +--------+           +-------------------+
       v                                        v
+-------------------+                 +---------------------+
|   dwarfs-viewer   |                 |   dwarfs-archiver   |
| (wxWidgets C++17) |                 |  (wxWidgets C++17)  |
+-------------------+                 +---------------------+
       |                                        |
       +--------+---------------+---------------+
                v               v
      dwarfs / dwarfsck   mkdwarfs / dwarfsextract / 7z / tar / unrar / unsquashfs

Standalone CLI converters (installed in bindir with man1 pages):
  - sqxz2dw  (SquashFS -> DwarFS via fuse2fs/mount or unsquashfs -> mkdwarfs)
  - iso2dw   (ISO9660/UDF -> DwarFS via read-only loop mount -> mkdwarfs)
  - zip2dw   (zip/7z/rar/tar* -> DwarFS via temp extraction -> mkdwarfs)
```

Shared path/mount rules live in `src/paths.{h,c}` and are linked into `dwarfs-fm`, `dwarfs-viewer`, `dwarfs-archiver`, `nemo-dwarfs.so`, and `caja-dwarfs.so`.

---

## 4. Functional Requirements

### 4.1 Path & Sibling Mount Rules (`src/paths.c`)
- **FR-PATH-1**: Recognized DwarFS image extensions (case-insensitive): `.dwarfs`, `.dwfs`, `.dw`.
- **FR-PATH-2**: `sibling_mount_path("/a/b/foo.dwarfs")` resolves to `"/a/b/foo"`.
- **FR-PATH-3**: `is_dwarfs_mount_dir(path)` checks `/proc/mounts` (matching canonical `realpath`) for `fstype` containing `dwarfs` (e.g. `fuse.dwarfs`).
- **FR-PATH-4**: `resolve_mount_dir(path)` accepts either an image path (returns its sibling dir) or a directory path (returns the directory itself).

### 4.2 File-Manager Helper CLI (`dwarfs-fm`)
- **FR-FM-1**: Commands:
  - `open PATH`: launch `dwarfs-viewer PATH` detached.
  - `check PATH`: launch `dwarfs-viewer --tab integrity PATH` detached.
  - `archive [PATH...]`: launch `dwarfs-archiver --mode archive --auto-start [PATH...]` detached.
  - `unarchive PATH`: launch `dwarfs-archiver --mode unarchive --auto-start PATH` detached.
  - `convert PATH`: launch `dwarfs-archiver --mode convert PATH` detached.
  - `mount PATH`: validate image extension, create sibling dir if needed, spawn `dwarfs PATH SIBLING` detached; idempotent if already mounted.
  - `unmount PATH`: resolve mount dir, run `fusermount3 -u` (fallback `fusermount -u`), and remove empty mount dir on success.
- **FR-FM-2**: Support `-v/--verbose`, `-q/--quiet`, `-h/--help`, `--version`.
- **FR-FM-3**: Ship bash completion (`dwarfs-fm.bash`) and man page (`man/dwarfs-fm.adoc`).

### 4.3 Native GUI Viewer (`dwarfs-viewer`)
- **FR-VIEW-1**: Default `.dwarfs` MIME handler (`application/x-dwarfs-image` → `dwarfs-viewer.desktop`). CLI interface:
  `dwarfs-viewer [--tab browse|content|navigator|metadata|integrity|fsck] [IMAGE]`, plus `-h/--help` and `--version`.
- **FR-VIEW-2**: Main window provides Nemo-style menu bar (`File`, `Edit`, `View`, `Go`, `Tools`, `Help`), toolbar (`Open`, radio tab buttons `Browse`/`Metadata`/`Integrity`, `Mount`, `Unmount`, `Refresh`), 3-tab `wxNotebook` (Browse default), and 3-pane status bar (item/selection count, image path, mount state).
- **FR-VIEW-3 — Auto-Mount / Auto-Unmount**: Opening an image automatically FUSE-mounts it at its sibling directory via `dwarfs`; closing the viewer (or switching to another image) automatically unmounts any mount created by the viewer and removes the empty mount directory.
- **FR-VIEW-4 — Browse Tab (Nemo-grade Read-Only File Manager)**:
  - Split `wxSplitterWindow` with lazy-loaded `wxTreeCtrl` (DirTree, toggleable via `F9`) and `wxListCtrl` (FileList) supporting **Icon** (`Ctrl+1`), **List** (`Ctrl+2`), and **Compact** (`Ctrl+3`) view modes.
  - Navigation toolbar: Back (`Alt+Left`), Forward (`Alt+Right`), Up (`Alt+Up`), Root (`Alt+Home`), editable Location bar (`Ctrl+L`), and toggleable Search/Filter bar (`Ctrl+F`, local + recursive).
  - Read-only Nemo feature parity: Show Hidden Files (`Ctrl+H`), Sort by Name/Size/Type/Modified + Asc/Desc + Folders First, Multi-select + Select All (`Ctrl+A`), Copy (`Ctrl+C`, `wxFileDataObject`), Copy Path (`Ctrl+Shift+C`), Extract/Copy To..., Open in System File Manager, Open in Terminal, RMB context menu, and read-only Properties dialog (`Alt+Return`). No mutating operations (no create dir, rename, delete, move, paste).
- **FR-VIEW-5 — Metadata Tab**: Runs `dwarfsck -i IMAGE -j -d version,history,metadata_summary` asynchronously off the UI thread and displays pretty-printed JSON (or ANSI-stripped error details).
- **FR-VIEW-6 — Integrity Tab**: Runs `dwarfsck -i IMAGE --check-integrity -v` capturing `stdout` and `stderr` separately via `libfdmux` and displaying them in distinct colors, with a pulsing progress gauge, `Stop` button (`SIGTERM`), and clear green/red exit status badge. Auto-starts when launched with `--tab integrity`.
- **FR-VIEW-7 — Clean lifecycle**: Closing the window stops any running integrity check, joins background threads, and auto-unmounts viewer-mounted images without crashes or hangs.

### 4.4 Native GUI Archiver (`dwarfs-archiver`)
- **FR-ARCH-1**: CLI interface:
  `dwarfs-archiver [--mode archive|unarchive|convert] [--out|-o PATH] [--auto-start] [--keep-open] [--open-folder|--no-open-folder] [PATH...]`, plus `-h/--help` and `--version`.
- **FR-ARCH-2 — Sources & Defaults**:
  - Single folder/file in Archive mode defaults output to `<path>.dwarfs` (trailing slashes stripped).
  - Multiple sources in Archive mode default output to `<common-parent>/archive.dwarfs` and use `mkdwarfs --input-list`.
  - Unarchive mode defaults output to sibling directory (strip image suffix) and auto-starts when launched from `dwarfs-fm unarchive`.
  - Convert mode defaults output to `<stem>.dwarfs`.
  - Explicit `-o`/`--out PATH` overrides default output.
- **FR-ARCH-3 — Options**:
  - Compression level (`0..9`, default `7`).
  - Optional UID/GID user mapping (resolves username via `getpwnam` and passes `--set-owner`/`--set-group` to `mkdwarfs`).
  - "Open containing/extracted folder when done" checkbox (opens containing folder and selects the output archive via `org.freedesktop.FileManager1.ShowItems` / file-manager fallback, or opens the extracted folder in Unarchive mode). Does **not** spawn `dwarfs-viewer`.
  - "Keep open after completion" checkbox (unchecked by default; when unchecked, the archiver exits automatically upon successful completion).
- **FR-ARCH-4 — Inline Progress & `libfdmux` Colored Output Window**:
  - No separate progress popup dialog; the main window embeds a `wxGauge` + `%` readout, **Pause/Resume** (`SIGSTOP`/`SIGCONT` on the child process group), and **Cancel** (`SIGTERM` on the child process group).
  - Only the **last output line** is shown as clickable status text on the main window; clicking it (or **View Output...** / `Ctrl+L`) opens the full `OutputDialog`.
  - `stdout` and `stderr` are captured separately via `libfdmux` (`fdmux_capture_fp` + `fdm_text_stream_push`) and rendered in different colors in `OutputDialog`.
- **FR-ARCH-5 — Convert Mode**:
  - Extracts `.sqfs`/`.sqxz`/`.squashfs` (`unsquashfs`), `.tar`/`.tgz`/`.tbz`/`.tbz2`/`.txz`/`.tzst`/`.tar.*` (`tar`), `.rar`/`.cbr` (`unrar`), and `.zip`/`.7z`/`.iso`/other (`7z` or `bsdtar`) to a temporary directory, unwraps single top-level directory if present, runs `mkdwarfs`, and always cleans up the temporary directory.

### 4.5 File-Manager RMB Plugins (`nemo-dwarfs.so`, `caja-dwarfs.so`)
- **FR-RMB-1**: Only activate on local `file://` URIs; return no items for remote schemes (e.g., `http://`, `sftp://`, `trash://`).
- **FR-RMB-2**: Present a top-level **DwarFS** submenu with context-sensitive actions:

| Selection Type | Open | Unarchive | Check integrity | Mount | Unmount | Archive | Convert to DwarFS |
|----------------|------|-----------|-----------------|-------|---------|---------|-------------------|
| Unmounted `.dwarfs`/`.dwfs`/`.dw` | Yes | Yes | Yes | Yes | No | No | No |
| Mounted `.dwarfs`/`.dwfs`/`.dw` (sibling is mounted) | Yes | Yes | Yes | No | Yes | No | No |
| Mounted DwarFS directory | No | No | No | No | Yes | Yes | No |
| Ordinary directory | No | No | No | No | No | Yes | No |
| Regular non-archive file(s) | No | No | No | No | No | Yes | No |
| Convertible archive (`.zip`, `.7z`, `.rar`, `.tar`, `.tar.*`, `.tgz`, `.txz`, `.tbz`, `.tbz2`, `.tzst`, `.sqfs`, `.sqxz`, `.squashfs`, `.iso`, `.cbz`, `.cbr`) | No | No | No | No | No | No | Yes |

- **FR-RMB-3**: Activating any item spawns `dwarfs-fm <subcommand> <local-paths...>` asynchronously via `PATH`.
- **FR-RMB-4**: Plugins compile cleanly with zero warnings against `libnemo-extension` and `libcaja-extension`.

### 4.6 CLI Converter Scripts (`sqxz2dw`, `iso2dw`, `zip2dw`)
- **FR-CLI-1**: Installed executable (`0755`) in `bindir`, each with an AsciiDoc man page installed in `mandir/man1`.
- **FR-CLI-2**: All three support:
  - `-o`, `--out FILE`: explicit output `.dwarfs` file (rejected when multiple input files are given).
  - `-m`, `--map-id USER`: map owner UID/GID via `mkdwarfs --set-owner`/`--set-group`.
  - `-f`, `--force`: overwrite existing output.
  - `-h`, `--help`.
- **FR-CLI-3**: Format-specific options:
  - `sqxz2dw`: `-u/--map-uid`, `-g/--map-gid`, `-b/--map-both` (ID-mapped bind mount).
  - `iso2dw`: `-u/--map-uid`, `-g/--map-gid`, `-b/--map-both` (ID-mapped bind mount).
  - `zip2dw`: `-t/--temp-dir DIR`.

### 4.7 Desktop Integration & Packaging
- **FR-PKG-1**: Install MIME definition (`data/mime/dwarfs-utils.xml`) for `application/x-dwarfs-image` (`*.dwarfs`, `*.dwfs`, `*.dw`) and `.desktop` files for `dwarfs-viewer` and `dwarfs-archiver`.
- **FR-PKG-2**: Debian split packages (`dwarfs-fm`, `dwarfs-viewer`, `dwarfs-archiver`, `caja-dwarfs`, `nemo-dwarfs`, meta `dwarfs-utils`) and RPM spec (`packaging/rpm/dwarfs-utils.spec`).
- **FR-PKG-3**: Dev symlink targets `ninja -C build install-symlinks` / `uninstall-symlinks` cover all binaries, scripts, plugins, man pages, MIME/desktop entries, completion, and docs.

---

## 5. Non-Functional Requirements

- **NFR-1 (Build cleanliness)**: Zero compiler warnings across all C and C++ targets under `warning_level=2`.
- **NFR-2 (Code modularity)**: Source files stay under 600 lines (passing `zfr lint` `ZL0001`).
- **NFR-3 (Responsiveness)**: All subprocess invocations (`dwarfsck`, `mkdwarfs`, `dwarfsextract`, extractors) run on worker threads; UI thread never blocks during long operations.
- **NFR-4 (Clean teardown)**: Temporary extraction directories, input-list files, and FUSE mounts created during tests or conversions are cleaned up on success, failure, or cancellation.
- **NFR-5 (Observability)**: Subprocess commands and ANSI-stripped output are visible in GUI logs for troubleshooting.

---

## 6. Verification & Acceptance Criteria

All suites run via `meson test -C build`:

1. **Unit tests**:
   - `paths`: sibling path derivation, image suffix detection, mount resolution.
   - `process`: ANSI stripping, JSON pretty-printing, byte formatting, archive extension stripping, subprocess capture & streaming.
2. **Nemo RMB Plugin Integration Test (`nemo_plugin`)**:
   - Dynamically loads `nemo-dwarfs.so` via `GTypeModule` (matching Nemo's extension loader).
   - Verifies exact DwarFS submenu items for unmounted image, mounted image, mounted directory, ordinary directory, regular file, convertible archives (`.zip`, `.tar.gz`, `.sqfs`, `.iso`), and remote URIs (`http://`).
   - Activates menu items and confirms exact `dwarfs-fm <cmd> <path>` invocation.
3. **GUI & Converter E2E Tests (headless Xvfb)**:
   - `dwarfs-archiver` E2E: launches real wxWidgets window under `xvfb-run`, archives a folder (`--auto-start`), archives multiple files, extracts via Unarchive mode, converts a `.zip` and `.tar.gz` via Convert mode, verifies output images with `dwarfsck --check-integrity` and verifies extracted contents.
   - `dwarfs-viewer` E2E: launches real wxWidgets window under `xvfb-run` on Metadata, Content (verifies live FUSE sibling mount & unmount), and Integrity tabs, exercises keyboard shortcuts (`Ctrl+1`/`2`/`3`, `Ctrl+Q`) and clean exit.
   - Real `nemo` RMB integration check under `xvfb-run`: verifies Nemo loads `nemo-dwarfs.so` cleanly, renders the **DwarFS** RMB submenu on directories and `.dwarfs` files, and dispatches to `dwarfs-fm` -> native wxWidgets apps.
   - Converter CLI E2E: verifies `zip2dw -o` and `sqxz2dw -u -o` end-to-end.
