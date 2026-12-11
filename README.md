# XaeromapViewer

[![GitHub Release](https://img.shields.io/github/v/release/blackmos233/XaeromapViewer)](https://github.com/blackmos233/XaeromapViewer/releases)
[![Windows Manual Build](https://github.com/blackmos233/XaeromapViewer/actions/workflows/build.yml/badge.svg)](https://github.com/blackmos233/XaeromapViewer/actions/workflows/build.yml)
[![License](https://img.shields.io/badge/License-Apache%202.0%20%2B%20Commons%20Clause-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows%20x64-lightgrey.svg)](#installation)
[![Language](https://img.shields.io/badge/C%2B%2B-23-00599C.svg)](#technical-overview)

An independent **Offline Minecraft Map Viewer** and **High-Resolution PNG Exporter** that reads **Xaero's World Map** exploration data (`region.xaero`) directly without launching Minecraft or Java.

- **Offline Map Viewing**: Browse explored worlds, dimensions, and cave layers directly from disk.
- **Direct Xaero Map Data Parsing**: Parses `region.xaero` Format `6.8` archives directly (not limited to `.xwmc` caches).
- **High-Resolution PNG Export**: Supports `1x` (1 block = 1 px) as well as `4x`, `8x`, and `16x` (1:1 vanilla 16x16 block textures) lossless PNG export.
- **Large Map Processing**: On-demand tiled viewport, bounded LRU + versioned disk cache, row-streaming PNG I/O, and memory-safe tile stitching.
- **Windows Desktop Application**: Native C++23 + Qt 6 GUI (`XaeromapViewer.exe`) and CLI (`xaero_cli.exe`).

---

## Screenshots

### Desktop GUI (`XaeromapViewer.exe`)
![XaeromapViewer GUI](docs/images/GUI.png)

### Exported Lossless Map Sample
![Exported Lossless PNG Map](docs/images/map.png)

---

## Features

- **Map Data Loading**
  - Auto-scans Xaero's World Map folders to discover servers/worlds, dimensions, `mw$default`, and `caves/` layers.
  - Reads `.zip` region archives directly with bounds-checked ZIP decompression and corruption isolation.
- **Map Rendering**
  - Minecraft 1.20.1 top-face block colors (999 vanilla blocks) and biome colormaps (64 biomes), with keyword-based fallback for modded blocks.
  - Water/translucent overlays, terrain height relief shading, and light-level shading.
  - Optional `1x` / `4x` / `8x` / `16x` (1:1 16x16 vanilla block texture atlas) rendering during export.
- **World and Dimension Selection**
  - Switch between multiple multiplayer servers/worlds, dimensions, and cave layers in the toolbar.
- **Coordinate Navigation**
  - Smooth pan and zoom-to-cursor with live Minecraft Block `(X, Z)`, Region `(rX, rZ)`, and zoom percentage readout.
- **Map Region Selection**
  - `Shift + Left-Drag` on the map canvas or enter exact `Min X / Min Z / Max X / Max Z` block coordinates.
- **High Resolution PNG Export & Multi-Tile Export**
  - **Single Full-Res PNG**: Row-by-row streaming `libpng` export with transparent unexplored areas and a `32768 px` safety limit.
  - **Tiled PNGs**: Configurable tile size (`1024`, `2048`, `4096`), `tiles_meta.json`, optional `preview.png`, and optional auto-stitching.
  - **Low-Memory Streaming Stitcher**: Built-in `stitchTiledPng` (`xaero_cli stitch` and GUI button) merges tiled PNGs row-by-row using ~20–30 MB RAM.
- **Offline Operation & Large Map Processing**
  - Bounded in-memory LRU cache + versioned disk cache (`cache/v1/`), background worker threads, and cancellation support.

---

## Compatibility & Support Matrix

| Item | Status / Requirement |
| :--- | :--- |
| **Minecraft Version** | Verified with **Minecraft 1.20.1** |
| **Xaero's World Map Format** | **Format `6.8`** (`0xFF 00 06 00 08`, full support) |
| **Dimensions** | Overworld, Nether, End, and modded dimensions / cave layers |
| **Operating System** | Windows 10 / Windows 11 (x64) |
| **Minecraft Client Required** | **No** |
| **Java Required** | **No** |

---

## Installation

1. Go to the [GitHub Releases](https://github.com/blackmos233/XaeromapViewer/releases) page and download `XaeromapViewer-windows-x64.zip`.
2. Extract the archive to any folder.
3. Run `XaeromapViewer.exe`.
4. Click **Open Map Folder** (`打开地图目录...`) and select your Xaero `world-map` directory.
5. Select a world/server and dimension layer, then browse or export PNGs.

---

## Xaero Map Directory Structure

Xaero's World Map typically stores multiplayer exploration data under:

```text
.minecraft/xaero/world-map/
└── Multiplayer_<server_identifier>/
    └── <dimension_name>/
        └── mw$default/
            ├── 0_0.zip
            ├── -1_0.zip
            └── caves/
```

You can select the top-level `world-map` folder, a specific `Multiplayer_*` folder, or a `mw$default` layer folder directly.

---

## Build Guide

### Requirements
- **Compiler**: MinGW-W64 GCC/G++ (GCC 13+ / 15.x with C++23 support)
- **CMake**: 3.25+
- **Build Tool**: Ninja
- **Dependencies**: Qt 6 (`Widgets`, `Concurrent`), `zlib`, `libpng`

### Configure & Build (Windows MinGW64 / MSYS2)

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Outputs are generated in `build/XaeromapViewer.exe`, `build/xaero_cli.exe`, and `build/test_core.exe`.

---

## Technical Overview

- **C++23 & Qt 6**: Modular core library (`xaero_core`) decoupled from the Qt 6 Widgets desktop frontend.
- **`region.xaero` Format 6.8 Parser**: Decodes `TileChunk`s, 4x4 `Tile`s, 16x16 `Pixel`s, NBT blockstate palettes, biome palettes, and overlays with bounds checking.
- **Coordinate System**: Uses mathematical floor division/modulo (`floorDiv` / `floorMod`) so negative Minecraft coordinates stitch across region boundaries without off-by-one truncation bugs.
- **Streaming PNG Encoding**: Uses `libpng` row-by-row streaming (`StreamingPngWriter` and `StreamingPngReader`) for both export and tile stitching.
- **Caching**: Versioned disk tile cache (`cache/v1/`) validated by source ZIP size, mtime, and render options, paired with a bounded memory LRU cache.

---

## FAQ

- **Cannot find map folder**: Check your `.minecraft/xaero/world-map/` (or modpack instance `xaero/world-map/`) path.
- **Unsupported format version**: Currently only Format `6.8` is supported; older pre-1.13 unversioned files or newer `7.x` formats display an explicit version error.
- **Corrupted region file**: Individual broken `.zip` files are logged as warnings and skipped without crashing the application.
- **Map appears blank**: Ensure the selected layer actually contains `*.zip` region files rather than only `.xwmc` cache files.
- **Large map export fails in Single PNG mode**: Single PNG mode enforces a `32768 px` dimension limit. Switch to **Tiled PNG** mode (`多张分块 PNG`) and optionally enable auto-stitching.
- **Missing Qt / MinGW DLLs**: Ensure all DLLs and `platforms/` / `imageformats/` folders from the release ZIP remain in the same directory as `XaeromapViewer.exe`.

---

## Roadmap

- [x] `region.xaero` Format 6.8 parser & ZIP reader
- [x] Minecraft 1.20.1 block colors, biome tinting, overlays, height & light shading
- [x] `16x16` (1:1) vanilla block texture atlas export (`1x / 4x / 8x / 16x`)
- [x] Multi-region stitching, negative coordinate floor math, tiled export & streaming stitcher
- [x] Qt 6 desktop GUI with Chinese localization
- [ ] Format `7.x` support (Planned)
- [ ] Modded block texture pack / mod JAR extraction (Planned)

---

## License & Third-Party Notices

This project is licensed under the **Apache License 2.0** with the **Commons Clause Condition v1.0** — see [LICENSE](LICENSE).  
Commercial sale of the Software or substantially derivative products/services is prohibited under the Commons Clause.

Third-party libraries and reference notices are documented in [LICENSES/](LICENSES):
- `zlib` (zlib License)
- `libpng` (libpng License)
- `Qt 6` (LGPLv3, dynamically linked)
- Reference studies: `DanDucky/XaerosMapFormat` (GPL-3.0, not linked/copied), `talamus/kotlin-xaero-mapmerger` (MIT)

## Contributing

Issues, bug reports, and pull requests are welcome via GitHub Issues and Pull Requests.

---

## 中文说明

**XaeromapViewer** 是一款无需启动 Minecraft 客户端或 Java 环境的离线 **Xaero's World Map** 地图浏览器与全分辨率 PNG 导出工具（Windows x64）。

### 主要特性
- 直接解析 Xaero 地图 `region.xaero`（Format `6.8`）区域 `.zip` 文件，支持多人服务器世界、下界/末地/模组维度与洞穴图层。
- 精确处理负坐标向下取整与跨区域无缝拼接。
- 支持 `1x`（1 方块 = 1 像素）及 `4x / 8x / 16x`（1:1 原版 `16×16` 方块贴图）无损 PNG 导出。
- 内置版本化磁盘缓存、内存 LRU 缓存、分块导出与低内存逐行流式分块拼接功能（拼接 GB 级大图仅占用约 20–30 MB 内存）。

### 快速使用
1. 前往 [Releases](https://github.com/blackmos233/XaeromapViewer/releases) 下载 `XaeromapViewer-windows-x64.zip` 并解压。
2. 运行 `XaeromapViewer.exe`。
3. 点击 **打开地图目录...** 选择 `.minecraft/xaero/world-map/`（或具体服务器/维度目录）。
4. 拖动浏览、滚轮缩放、`Shift + 左键` 框选导出区域，选择 **单张完整 PNG** 或 **多张分块 PNG**（可勾选自动流式拼接）即可导出。
