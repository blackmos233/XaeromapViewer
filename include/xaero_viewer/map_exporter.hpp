#pragma once

#include "xaero_viewer/map_scanner.hpp"
#include "xaero_viewer/region_renderer.hpp"
#include "xaero_viewer/tile_cache.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace xaero_viewer {

struct ExportBounds {
    int32_t minBlockX = 0;
    int32_t minBlockZ = 0;
    int32_t maxBlockX = 511; // inclusive
    int32_t maxBlockZ = 511; // inclusive

    int64_t width() const { return static_cast<int64_t>(maxBlockX) - minBlockX + 1; }
    int64_t height() const { return static_cast<int64_t>(maxBlockZ) - minBlockZ + 1; }
};

ExportBounds boundsFromLayer(const MapLayerInfo& layer);

struct ExportOptions {
    RenderOptions renderOptions{};
    int tileSize = 2048;                // for tiled export
    bool writePreview = true;           // for tiled export
    bool skipEmptyTiles = true;         // skip 100% transparent tiles
    bool resumeExisting = false;        // skip tiles already written on disk
    int maxThreads = 4;                 // bounded concurrency
    int maxSinglePngDimension = 32768;  // safety limit for single PNG
};

using ProgressCallback = std::function<void(int completedSteps, int totalSteps, const std::string& message)>;

struct ExportResult {
    bool ok = false;
    int tilesWritten = 0;
    int regionsProcessed = 0;
    std::vector<std::string> warnings;
    std::string error;
};

ExportResult exportSinglePng(
    const MapLayerInfo& layer,
    const ExportBounds& bounds,
    const std::filesystem::path& outputPng,
    RegionTileCache& cache,
    const ExportOptions& options = {},
    const ProgressCallback& onProgress = nullptr,
    const std::atomic<bool>* cancelFlag = nullptr
);

ExportResult exportTiledPng(
    const MapLayerInfo& layer,
    const ExportBounds& bounds,
    const std::filesystem::path& outputDir,
    RegionTileCache& cache,
    const ExportOptions& options = {},
    const ProgressCallback& onProgress = nullptr,
    const std::atomic<bool>* cancelFlag = nullptr
);

// Stitches a tiled PNG export directory (reading tiles_meta.json) into a single lossless PNG
// using row-by-row streaming I/O so memory usage stays under ~20-30 MB even for 1GB+ outputs.
ExportResult stitchTiledPng(
    const std::filesystem::path& tiledDir,
    const std::filesystem::path& outputPng,
    const ProgressCallback& onProgress = nullptr,
    const std::atomic<bool>* cancelFlag = nullptr
);

} // namespace xaero_viewer
