# dwarfs-utils

面向 [DwarFS](https://github.com/mhx/dwarfs) 文件系统镜像的桌面工具集：
原生 wxWidgets 查看器与打包器 GUI、文件管理器插件以及命令行转换工具。

## 组件

| 包 / 程序 | 作用 |
|-----------|------|
| `dwarfs-fm` | 命令行助手：打开 / 打包 / 解包 / 校验 / 转换 / 挂载 / 卸载 |
| `dwarfs-viewer` | 原生 wxWidgets GUI — 元数据、内容导航（FUSE）、完整性检查 |
| `dwarfs-archiver` | 原生 wxWidgets GUI — 创建、解压、转换；进度对话框；完成后可打开查看器 |
| `sqxz2dw` | 命令行转换器：SquashFS（`.sqfs`、`.sqxz`、`.squashfs`）→ `.dwarfs` |
| `iso2dw` | 命令行转换器：ISO9660/UDF（`.iso`）→ `.dwarfs` |
| `zip2dw` | 命令行转换器：常见归档（`.zip`、`.7z`、`.rar`、`.tar*`、`.tgz` 等）→ `.dwarfs` |
| `caja-dwarfs` | Caja 右键 **DwarFS** 子菜单 |
| `nemo-dwarfs` | Nemo 右键 **DwarFS** 子菜单 |

### 右键菜单（DwarFS 子菜单）

- **Open** — `.dw` / `.dwfs` / `.dwarfs` 的默认打开方式
- **Archive** / **Unarchive** / **Check integrity**
- **Convert to DwarFS** — 将 zip、rar、7z、tar、squashfs、iso 等转为 DwarFS
- **Mount** — FUSE 挂载到同级目录（去掉镜像后缀）
- **Unmount** — 可对镜像或同级/挂载目录使用

挂载规则：`archive.dwarfs` → 同目录下的 `./archive`。

## 构建

所有组件（命令行工具、原生 wxWidgets GUI、Caja/Nemo 插件与 man 手册页）均通过单次 Meson 构建完成：

```bash
sudo apt install meson ninja-build gcc g++ pkg-config asciidoctor \
  libbas-c-dev libwxgtk3.2-dev libcaja-extension-dev libnemo-extension-dev libgtk-3-dev
meson setup build
ninja -C build
meson test -C build
```

## 运行时依赖

- DwarFS 工具：`mkdwarfs`、`dwarfs`、`dwarfsck`、`dwarfsextract`
- `fuse3` / `fusermount3`
- 转换功能建议安装：`7z`、`tar`、`unrar` 与/或 `unsquashfs`

## 许可证

Copyright (C) 2026 Lenik \<dwarfs-utils@bodz.net\>

采用 **AGPL-3.0-or-later** 许可。完整文本及补充条款（含反 AI 限制）见 `LICENSE`。
