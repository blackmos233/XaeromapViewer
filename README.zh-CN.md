# XaeromapViewer

[English](README.md) | **简体中文**

[![GitHub Release](https://img.shields.io/github/v/release/blackmos233/XaeromapViewer)](https://github.com/blackmos233/XaeromapViewer/releases)
[![Windows Manual Build](https://github.com/blackmos233/XaeromapViewer/actions/workflows/build.yml/badge.svg)](https://github.com/blackmos233/XaeromapViewer/actions/workflows/build.yml)
[![License](https://img.shields.io/badge/License-Apache%202.0%20%2B%20Commons%20Clause-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows%20x64-lightgrey.svg)](#安装与使用)
[![Language](https://img.shields.io/badge/C%2B%2B-23-00599C.svg)](#技术实现)

一款无需启动 Minecraft 客户端或 Java 环境的离线 **Xaero's World Map** 地图浏览器与高分辨率无损 PNG 导出工具（Windows x64）。

- **离线浏览地图**：直接从本地磁盘加载已探索的世界、维度与洞穴图层。
- **直接解析原始数据**：完整解析 `region.xaero`（Format `6.8`）压缩归档，不依赖 `.xwmc` 缓存文件。
- **高分辨率 PNG 导出**：支持 `1x`（1 方块 = 1 像素）及 `4x / 8x / 16x`（1:1 原版 `16×16` 方块贴图）无损 PNG 导出。
- **超大地图支持**：按需瓦片化视口渲染、版本化磁盘缓存、内存 LRU 缓存、分块导出与低内存逐行流式拼接。
- **双语桌面界面**：原生 C++23 + Qt 6 桌面程序（`XaeromapViewer.exe`），支持工具栏下拉框实时切换 **简体中文 / English**，并提供命令行工具 `xaero_cli.exe`。

---

## 界面截图

### 桌面主界面（`XaeromapViewer.exe`）
![XaeromapViewer GUI](docs/images/GUI.png)

### 无损导出地图示例
![Exported Lossless PNG Map](docs/images/map.png)

---

## 功能特性

- **地图数据扫描与加载**
  - 自动扫描 Xaero 世界地图根目录，识别多人服务器/存档、维度、主图层（`mw$default`）及洞穴图层（`caves/`）。
  - 直接解压并解析区域 `.zip` 文件内的 `region.xaero`，内置边界检查与单区域损坏隔离。
- **地图渲染**
  - 内置从 Mojang 官方 Minecraft 1.20.1 客户端提取的 999 种方块顶面颜色与 64 种生物群系染色表，并为模组方块提供关键词启发式颜色回退。
  - 支持水体/半透明覆盖层混合、地形高度起伏阴影与光照等级渲染。
  - 导出时支持 `1x / 4x / 8x / 16x`（原版 `16×16` 方块贴图 1:1 绘制）。
- **坐标定位与区域框选**
  - 平滑拖拽与以鼠标为中心的滚轮缩放，状态栏实时显示方块坐标 `(X, Z)`、区域坐标 `(rX, rZ)` 与缩放比例。
  - 支持在画布上按住 `Shift + 左键` 框选导出区域，或手动输入精确坐标范围。
- **无损 PNG 导出与流式拼接**
  - **单张完整 PNG**：基于 `libpng` 逐行流式写入，未探索区域保持透明背景（单张上限 `32768 px`）。
  - **多张分块 PNG**：可自定义分块尺寸（`1024 / 2048 / 4096`），自动跳过全空白分块，并生成 `tiles_meta.json` 与 `preview.png`。
  - **低内存流式分块拼接**：内置 `stitchTiledPng`（GUI 独立按钮 / 自动拼接勾选项，以及 `xaero_cli stitch`），逐行流式读取与合并分块，拼接 GB 级整图仅占用约 20–30 MB 内存。

---

## 兼容与支持情况

| 项目 | 支持状态 / 要求 |
| :--- | :--- |
| **Minecraft 版本** | 已验证 **Minecraft 1.20.1** |
| **Xaero's World Map 格式** | **Format `6.8`**（`0xFF 00 06 00 08`，完整支持） |
| **支持维度** | 主世界、下界、末地、模组维度及洞穴图层 |
| **操作系统** | Windows 10 / Windows 11 (x64) |
| **需要 Minecraft 客户端** | **否** |
| **需要 Java 环境** | **否** |

---

## 安装与使用

1. 前往 [GitHub Releases](https://github.com/blackmos233/XaeromapViewer/releases) 下载 `XaeromapViewer-windows-x64.zip`。
2. 解压至任意目录。
3. 运行 `XaeromapViewer.exe`（如需英文界面可在顶部工具栏「语言」下拉框切换 `English`）。
4. 点击 **打开地图目录...**，选择 `.minecraft/xaero/world-map/`（或特定服务器/维度目录）。
5. 浏览地图、框选区域并选择 **单张完整 PNG** 或 **多张分块 PNG** 进行导出。

---

## Xaero 地图目录说明

Xaero's World Map 通常将多人服务器探索数据存放在：

```text
.minecraft/xaero/world-map/
└── Multiplayer_<服务器标识>/
    └── <维度名称>/
        └── mw$default/
            ├── 0_0.zip
            ├── -1_0.zip
            └── caves/
```

你可以直接选择最外层的 `world-map` 目录，也可以直接选择某个服务器或维度图层目录。

---

## 从源码构建

### 环境要求
- **编译器**：MinGW-W64 GCC/G++（GCC 13+ / 15.x，支持 C++23）
- **CMake**：3.25+
- **构建工具**：Ninja
- **依赖库**：Qt 6（`Widgets`、`Concurrent`）、`zlib`、`libpng`

### 编译与测试命令（Windows MinGW64 / MSYS2）

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build -j
ctest --test-dir build --output-on-failure
```

编译产物位于 `build/XaeromapViewer.exe`、`build/xaero_cli.exe` 与 `build/test_core.exe`。

---

## 技术实现

- **C++23 与 Qt 6**：核心解析/渲染库 `xaero_core` 与 Qt 6 Widgets 前端完全解耦。
- **Format `6.8` 二进制解析**：完整解析 `TileChunk`、4×4 `Tile`、16×16 `Pixel`、NBT 方块状态调色板、生物群系调色板与覆盖层。
- **数学向下取整坐标系统**：使用 `floorDiv` / `floorMod` 处理负坐标，避免 C++ 整数除法向零截断造成的跨区域错位。
- **流式 PNG I/O**：`StreamingPngWriter` 与 `StreamingPngReader` 均基于 `libpng` 逐行读写，大幅降低超大地图的内存占用。
- **缓存机制**：`cache/v1/` 版本化磁盘缓存（校验源文件大小、修改时间与渲染参数哈希）配合有界内存 LRU 缓存。

---

## 常见问题

- **找不到地图目录**：请检查游戏客户端或整合包目录下的 `.minecraft/xaero/world-map/`。
- **提示不支持的格式版本**：当前仅支持 Format `6.8`，旧版无版本头格式或新版 `7.x` 格式会给出明确错误提示。
- **地图显示为空白**：请确认所选图层目录下存在 `*.zip` 区域文件，而不仅仅是 `.xwmc` 缓存文件。
- **单张 PNG 导出失败**：单张导出有 `32768 px` 安全上限；超大地图或高倍率导出请使用 **多张分块 PNG**（可勾选自动流式拼接）。
- **提示缺少 Qt 或 MinGW DLL**：请确保发布包内的所有 DLL 以及 `platforms/`、`imageformats/`、`assets/` 目录与 `XaeromapViewer.exe` 位于同一目录下。

---

## 许可证与第三方说明

本项目基于 **Apache License 2.0** 附加 **Commons Clause Condition v1.0** 发布，详情见 [LICENSE](LICENSE)。  
根据 Commons Clause 附加条款，禁止将本软件或其核心衍生产品用于商业销售或商业托管服务。

第三方依赖与参考项目声明见 [LICENSES/](LICENSES)：
- `zlib`（zlib License）
- `libpng`（libpng License）
- `Qt 6`（LGPLv3，动态链接）
- 格式研究参考：`DanDucky/XaerosMapFormat`（GPL-3.0，未链接或合入代码）、`talamus/kotlin-xaero-mapmerger`（MIT）
