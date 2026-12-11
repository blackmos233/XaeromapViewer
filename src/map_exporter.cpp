#include "xaero_viewer/map_exporter.hpp"
#include "xaero_viewer/coord_math.hpp"
#include "xaero_viewer/png_writer.hpp"
#include "xaero_viewer/region_parser.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <future>
#include <regex>
#include <unordered_map>

namespace xaero_viewer {

ExportBounds boundsFromLayer(const MapLayerInfo& layer) {
    if (layer.regions.empty()) {
        return {};
    }
    return {
        layer.minRegionX * 512,
        layer.minRegionZ * 512,
        layer.maxRegionX * 512 + 511,
        layer.maxRegionZ * 512 + 511
    };
}

namespace {

int sanitizeExportScale(int s) {
    if (s >= 16) return 16;
    if (s >= 8) return 8;
    if (s >= 4) return 4;
    return 1;
}

struct PairHash {
    size_t operator()(const std::pair<int32_t, int32_t>& p) const noexcept {
        uint64_t k = (static_cast<uint64_t>(static_cast<uint32_t>(p.first)) << 32) |
                     static_cast<uint32_t>(p.second);
        return std::hash<uint64_t>{}(k);
    }
};

using RegionLookup = std::unordered_map<std::pair<int32_t, int32_t>, const RegionFileInfo*, PairHash>;

RegionLookup buildRegionLookup(const MapLayerInfo& layer) {
    RegionLookup lookup;
    lookup.reserve(layer.regions.size());
    for (const auto& r : layer.regions) {
        lookup[{r.regionX, r.regionZ}] = &r;
    }
    return lookup;
}

std::vector<CachedRegionTile> fetchRegionRow(
    const RegionLookup& lookup,
    int32_t minRx,
    int32_t maxRx,
    int32_t rz,
    RegionTileCache& cache,
    const RenderOptions& renderOpts,
    int maxThreads,
    std::vector<std::string>& warnings,
    int& regionsProcessed
) {
    const int count = maxRx - minRx + 1;
    std::vector<CachedRegionTile> rowTiles(static_cast<size_t>(count));

    const int threads = std::clamp(maxThreads, 1, 8);
    int idx = 0;
    while (idx < count) {
        std::vector<std::pair<int, std::future<CachedRegionTile>>> batch;
        for (int b = 0; b < threads && idx < count; ++b, ++idx) {
            int32_t rx = minRx + idx;
            auto it = lookup.find({rx, rz});
            if (it == lookup.end()) {
                continue;
            }
            const auto zipPath = it->second->zipPath;
            batch.emplace_back(idx, std::async(std::launch::async, [&, zipPath, rx, rz]() {
                return cache.getOrRenderRegion(zipPath, rx, rz, renderOpts);
            }));
        }
        for (auto& [slot, fut] : batch) {
            auto tile = fut.get();
            if (!tile.ok) {
                warnings.push_back(tile.error);
            } else {
                regionsProcessed++;
            }
            rowTiles[static_cast<size_t>(slot)] = std::move(tile);
        }
    }
    return rowTiles;
}

struct DecodedRegionEntry {
    bool ok = false;
    RegionData region;
    PreparedRegionRender prep;
    std::string error;
};

std::vector<DecodedRegionEntry> fetchDecodedRow(
    const RegionLookup& lookup,
    int32_t minRx,
    int32_t maxRx,
    int32_t rz,
    int maxThreads,
    std::vector<std::string>& warnings,
    int& regionsProcessed
) {
    const int count = maxRx - minRx + 1;
    std::vector<DecodedRegionEntry> row(static_cast<size_t>(count));
    const int threads = std::clamp(maxThreads, 1, 8);
    int idx = 0;
    while (idx < count) {
        std::vector<std::pair<int, std::future<DecodedRegionEntry>>> batch;
        for (int b = 0; b < threads && idx < count; ++b, ++idx) {
            int32_t rx = minRx + idx;
            auto it = lookup.find({rx, rz});
            if (it == lookup.end()) {
                continue;
            }
            const auto zipPath = it->second->zipPath;
            batch.emplace_back(idx, std::async(std::launch::async, [zipPath]() {
                DecodedRegionEntry entry;
                auto pr = loadRegionFromZip(zipPath);
                if (!pr.ok) {
                    entry.error = std::move(pr.error);
                    return entry;
                }
                entry.region = std::move(pr.region);
                entry.prep = prepareRegionRender(entry.region);
                entry.ok = true;
                return entry;
            }));
        }
        for (auto& [slot, fut] : batch) {
            auto entry = fut.get();
            if (!entry.ok && !entry.error.empty()) {
                warnings.push_back(entry.error);
            } else if (entry.ok) {
                regionsProcessed++;
            }
            row[static_cast<size_t>(slot)] = std::move(entry);
        }
    }
    return row;
}

} // namespace

ExportResult exportSinglePng(
    const MapLayerInfo& layer,
    const ExportBounds& bounds,
    const std::filesystem::path& outputPng,
    RegionTileCache& cache,
    const ExportOptions& options,
    const ProgressCallback& onProgress,
    const std::atomic<bool>* cancelFlag
) {
    ExportResult res;
    const int scale = sanitizeExportScale(options.renderOptions.pixelsPerBlock);
    const int64_t bw = bounds.width();
    const int64_t bh = bounds.height();
    if (bw <= 0 || bh <= 0) {
        res.error = "export bounds width/height must be positive";
        return res;
    }

    const int64_t w = bw * scale;
    const int64_t h = bh * scale;
    if (w > options.maxSinglePngDimension || h > options.maxSinglePngDimension) {
        res.error = std::format(
            "selected output ({}x{} px at {}x scale) exceeds single-PNG safety limit ({} px); please use Tiled PNG export mode or smaller bounds",
            w, h, scale, options.maxSinglePngDimension
        );
        return res;
    }

    StreamingPngWriter writer;
    auto openRes = writer.open(outputPng, static_cast<int>(w), static_cast<int>(h));
    if (!openRes.ok) {
        res.error = openRes.error;
        return res;
    }

    const auto lookup = buildRegionLookup(layer);
    const int32_t minRx = static_cast<int32_t>(floorDiv(bounds.minBlockX, 512));
    const int32_t maxRx = static_cast<int32_t>(floorDiv(bounds.maxBlockX, 512));
    const int32_t minRz = static_cast<int32_t>(floorDiv(bounds.minBlockZ, 512));
    const int32_t maxRz = static_cast<int32_t>(floorDiv(bounds.maxBlockZ, 512));
    const int totalRows = maxRz - minRz + 1;

    std::vector<uint8_t> scanline(static_cast<size_t>(w) * 4, 0);

    for (int32_t rz = minRz; rz <= maxRz; ++rz) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            res.error = "export cancelled by user";
            return res;
        }

        if (onProgress) {
            onProgress(rz - minRz, totalRows, std::format("Rendering region row Z={} ({}x)", rz, scale));
        }

        const int64_t regWorldZ0 = static_cast<int64_t>(rz) * 512;
        const int zStart = static_cast<int>(std::max<int64_t>(0, bounds.minBlockZ - regWorldZ0));
        const int zEnd = static_cast<int>(std::min<int64_t>(511, bounds.maxBlockZ - regWorldZ0));

        if (scale == 1) {
            auto rowTiles = fetchRegionRow(
                lookup, minRx, maxRx, rz, cache, options.renderOptions,
                options.maxThreads, res.warnings, res.regionsProcessed
            );

            for (int localZ = zStart; localZ <= zEnd; ++localZ) {
                std::fill(scanline.begin(), scanline.end(), 0);
                for (int32_t rx = minRx; rx <= maxRx; ++rx) {
                    const auto& tile = rowTiles[static_cast<size_t>(rx - minRx)];
                    if (!tile.ok || !tile.rgba) continue;

                    const int64_t regWorldX0 = static_cast<int64_t>(rx) * 512;
                    const int xStart = static_cast<int>(std::max<int64_t>(0, bounds.minBlockX - regWorldX0));
                    const int xEnd = static_cast<int>(std::min<int64_t>(511, bounds.maxBlockX - regWorldX0));
                    if (xStart > xEnd) continue;

                    const int copyPixels = xEnd - xStart + 1;
                    const size_t srcOffset = (static_cast<size_t>(localZ) * 512 + static_cast<size_t>(xStart)) * 4;
                    const size_t dstOffset = static_cast<size_t>((regWorldX0 + xStart) - bounds.minBlockX) * 4;
                    std::copy_n(
                        tile.rgba->data() + srcOffset,
                        static_cast<size_t>(copyPixels) * 4,
                        scanline.data() + dstOffset
                    );
                }

                auto wr = writer.writeRow(scanline);
                if (!wr.ok) {
                    res.error = wr.error;
                    return res;
                }
            }
        } else {
            auto decodedRow = fetchDecodedRow(
                lookup, minRx, maxRx, rz,
                options.maxThreads, res.warnings, res.regionsProcessed
            );

            for (int localZ = zStart; localZ <= zEnd; ++localZ) {
                for (int subZ = 0; subZ < scale; ++subZ) {
                    std::fill(scanline.begin(), scanline.end(), 0);
                    for (int32_t rx = minRx; rx <= maxRx; ++rx) {
                        const auto& entry = decodedRow[static_cast<size_t>(rx - minRx)];
                        if (!entry.ok) continue;

                        const int64_t regWorldX0 = static_cast<int64_t>(rx) * 512;
                        const int xStart = static_cast<int>(std::max<int64_t>(0, bounds.minBlockX - regWorldX0));
                        const int xEnd = static_cast<int>(std::min<int64_t>(511, bounds.maxBlockX - regWorldX0));
                        if (xStart > xEnd) continue;

                        const size_t dstOffset = static_cast<size_t>((regWorldX0 + xStart) - bounds.minBlockX) * scale * 4;
                        renderRegionScanline(
                            entry.region, entry.prep, localZ, subZ, xStart, xEnd,
                            scanline.data() + dstOffset, options.renderOptions
                        );
                    }

                    auto wr = writer.writeRow(scanline);
                    if (!wr.ok) {
                        res.error = wr.error;
                        return res;
                    }
                }
            }
        }
    }

    auto fin = writer.finish();
    if (!fin.ok) {
        res.error = fin.error;
        return res;
    }

    if (onProgress) {
        onProgress(totalRows, totalRows, "Single PNG export complete");
    }
    res.tilesWritten = 1;
    res.ok = true;
    return res;
}

ExportResult exportTiledPng(
    const MapLayerInfo& layer,
    const ExportBounds& bounds,
    const std::filesystem::path& outputDir,
    RegionTileCache& cache,
    const ExportOptions& options,
    const ProgressCallback& onProgress,
    const std::atomic<bool>* cancelFlag
) {
    ExportResult res;
    const int scale = sanitizeExportScale(options.renderOptions.pixelsPerBlock);
    const int64_t bw = bounds.width();
    const int64_t bh = bounds.height();
    if (bw <= 0 || bh <= 0) {
        res.error = "export bounds width/height must be positive";
        return res;
    }

    const int64_t totalW = bw * scale;
    const int64_t totalH = bh * scale;
    // Align tileSize to a multiple of `scale` so block boundaries align cleanly inside tiles
    int tileSize = std::clamp(options.tileSize, 256, 8192);
    tileSize = std::max(scale, (tileSize / scale) * scale);
    const int tileBlocks = tileSize / scale;

    std::error_code ec;
    const std::filesystem::path tilesDir = outputDir / "tiles";
    std::filesystem::create_directories(tilesDir, ec);
    if (ec) {
        res.error = std::format("failed to create output directory {}: {}", tilesDir.string(), ec.message());
        return res;
    }

    const int tilesX = static_cast<int>((totalW + tileSize - 1) / tileSize);
    const int tilesZ = static_cast<int>((totalH + tileSize - 1) / tileSize);
    const int totalTiles = tilesX * tilesZ;

    const auto lookup = buildRegionLookup(layer);

    struct TileMeta {
        int tx;
        int tz;
        int32_t minX;
        int32_t minZ;
        int width;
        int height;
        std::string filename;
    };
    std::vector<TileMeta> writtenMeta;

    const int previewMax = 1024;
    const double previewScale = std::min(1.0, static_cast<double>(previewMax) / static_cast<double>(std::max(totalW, totalH)));
    const int prevW = std::max(1, static_cast<int>(std::lround(totalW * previewScale)));
    const int prevH = std::max(1, static_cast<int>(std::lround(totalH * previewScale)));
    std::vector<uint8_t> previewBuf;
    if (options.writePreview) {
        previewBuf.assign(static_cast<size_t>(prevW) * prevH * 4, 0);
    }

    int completed = 0;
    for (int tz = 0; tz < tilesZ; ++tz) {
        for (int tx = 0; tx < tilesX; ++tx) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                res.error = "tiled export cancelled by user";
                return res;
            }

            const int32_t tileMinX = bounds.minBlockX + tx * tileBlocks;
            const int32_t tileMinZ = bounds.minBlockZ + tz * tileBlocks;
            const int tbw = static_cast<int>(std::min<int64_t>(tileBlocks, bounds.maxBlockX - tileMinX + 1));
            const int tbh = static_cast<int>(std::min<int64_t>(tileBlocks, bounds.maxBlockZ - tileMinZ + 1));
            const int tw = tbw * scale;
            const int th = tbh * scale;

            const std::string fname = std::format("tile_{}_{}.png", tx, tz);
            const std::filesystem::path tilePath = tilesDir / fname;

            if (onProgress) {
                onProgress(completed, totalTiles, std::format("Exporting {} ({}x{})", fname, tw, th));
            }
            completed++;

            if (options.resumeExisting && std::filesystem::exists(tilePath, ec) && std::filesystem::file_size(tilePath, ec) > 0) {
                writtenMeta.push_back({tx, tz, tileMinX, tileMinZ, tw, th, fname});
                continue;
            }

            const int32_t minRx = static_cast<int32_t>(floorDiv(tileMinX, 512));
            const int32_t maxRx = static_cast<int32_t>(floorDiv(tileMinX + tbw - 1, 512));
            const int32_t minRz = static_cast<int32_t>(floorDiv(tileMinZ, 512));
            const int32_t maxRz = static_cast<int32_t>(floorDiv(tileMinZ + tbh - 1, 512));

            bool anyRegionExists = false;
            for (int32_t rz = minRz; rz <= maxRz && !anyRegionExists; ++rz) {
                for (int32_t rx = minRx; rx <= maxRx; ++rx) {
                    if (lookup.contains({rx, rz})) {
                        anyRegionExists = true;
                        break;
                    }
                }
            }
            if (!anyRegionExists && options.skipEmptyTiles) {
                continue;
            }

            std::vector<uint8_t> tileBuf(static_cast<size_t>(tw) * th * 4, 0);
            bool hasVisiblePixel = false;

            for (int32_t rz = minRz; rz <= maxRz; ++rz) {
                const int64_t regWorldZ0 = static_cast<int64_t>(rz) * 512;
                const int zStart = static_cast<int>(std::max<int64_t>(0, tileMinZ - regWorldZ0));
                const int zEnd = static_cast<int>(std::min<int64_t>(511, (tileMinZ + tbh - 1) - regWorldZ0));

                if (scale == 1) {
                    auto rowTiles = fetchRegionRow(
                        lookup, minRx, maxRx, rz, cache, options.renderOptions,
                        options.maxThreads, res.warnings, res.regionsProcessed
                    );

                    for (int32_t rx = minRx; rx <= maxRx; ++rx) {
                        const auto& regTile = rowTiles[static_cast<size_t>(rx - minRx)];
                        if (!regTile.ok || !regTile.rgba) continue;

                        const int64_t regWorldX0 = static_cast<int64_t>(rx) * 512;
                        const int xStart = static_cast<int>(std::max<int64_t>(0, tileMinX - regWorldX0));
                        const int xEnd = static_cast<int>(std::min<int64_t>(511, (tileMinX + tbw - 1) - regWorldX0));
                        if (xStart > xEnd) continue;

                        const int copyPixels = xEnd - xStart + 1;
                        for (int localZ = zStart; localZ <= zEnd; ++localZ) {
                            const int dstY = static_cast<int>((regWorldZ0 + localZ) - tileMinZ);
                            const int dstX = static_cast<int>((regWorldX0 + xStart) - tileMinX);
                            const size_t srcOff = (static_cast<size_t>(localZ) * 512 + static_cast<size_t>(xStart)) * 4;
                            const size_t dstOff = (static_cast<size_t>(dstY) * tw + static_cast<size_t>(dstX)) * 4;
                            std::copy_n(regTile.rgba->data() + srcOff, static_cast<size_t>(copyPixels) * 4, tileBuf.data() + dstOff);

                            if (!hasVisiblePixel) {
                                for (int px = 0; px < copyPixels; ++px) {
                                    if (tileBuf[dstOff + static_cast<size_t>(px) * 4 + 3] > 0) {
                                        hasVisiblePixel = true;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                } else {
                    auto decodedRow = fetchDecodedRow(
                        lookup, minRx, maxRx, rz,
                        options.maxThreads, res.warnings, res.regionsProcessed
                    );

                    for (int32_t rx = minRx; rx <= maxRx; ++rx) {
                        const auto& entry = decodedRow[static_cast<size_t>(rx - minRx)];
                        if (!entry.ok) continue;

                        const int64_t regWorldX0 = static_cast<int64_t>(rx) * 512;
                        const int xStart = static_cast<int>(std::max<int64_t>(0, tileMinX - regWorldX0));
                        const int xEnd = static_cast<int>(std::min<int64_t>(511, (tileMinX + tbw - 1) - regWorldX0));
                        if (xStart > xEnd) continue;

                        const int copyPx = (xEnd - xStart + 1) * scale;
                        const int dstX = static_cast<int>((regWorldX0 + xStart) - tileMinX) * scale;

                        for (int localZ = zStart; localZ <= zEnd; ++localZ) {
                            const int dstBlockY = static_cast<int>((regWorldZ0 + localZ) - tileMinZ);
                            for (int subZ = 0; subZ < scale; ++subZ) {
                                const int dstY = dstBlockY * scale + subZ;
                                const size_t dstOff = (static_cast<size_t>(dstY) * tw + static_cast<size_t>(dstX)) * 4;
                                renderRegionScanline(
                                    entry.region, entry.prep, localZ, subZ, xStart, xEnd,
                                    tileBuf.data() + dstOff, options.renderOptions
                                );
                                if (!hasVisiblePixel) {
                                    for (int px = 0; px < copyPx; ++px) {
                                        if (tileBuf[dstOff + static_cast<size_t>(px) * 4 + 3] > 0) {
                                            hasVisiblePixel = true;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            if (!hasVisiblePixel && options.skipEmptyTiles) {
                continue;
            }

            auto wr = writeRgbaPng(tilePath, tw, th, tileBuf);
            if (!wr.ok) {
                res.error = wr.error;
                return res;
            }
            res.tilesWritten++;
            writtenMeta.push_back({tx, tz, tileMinX, tileMinZ, tw, th, fname});

            if (options.writePreview) {
                const int tilePxX0 = tx * tileSize;
                const int tilePxY0 = tz * tileSize;
                for (int py = 0; py < prevH; ++py) {
                    const int64_t gPy = static_cast<int64_t>(std::floor(py / previewScale));
                    if (gPy < tilePxY0 || gPy >= tilePxY0 + th) continue;
                    const int ly = static_cast<int>(gPy - tilePxY0);

                    for (int px = 0; px < prevW; ++px) {
                        const int64_t gPx = static_cast<int64_t>(std::floor(px / previewScale));
                        if (gPx < tilePxX0 || gPx >= tilePxX0 + tw) continue;
                        const int lx = static_cast<int>(gPx - tilePxX0);

                        const size_t sOff = (static_cast<size_t>(ly) * tw + static_cast<size_t>(lx)) * 4;
                        const size_t dOff = (static_cast<size_t>(py) * prevW + static_cast<size_t>(px)) * 4;
                        std::copy_n(tileBuf.data() + sOff, 4, previewBuf.data() + dOff);
                    }
                }
            }
        }
    }

    if (options.writePreview) {
        auto pwr = writeRgbaPng(outputDir / "preview.png", prevW, prevH, previewBuf);
        if (!pwr.ok) {
            res.warnings.push_back(std::format("preview.png write failed: {}", pwr.error));
        }
    }

    std::ofstream metaOut(outputDir / "tiles_meta.json", std::ios::trunc);
    if (metaOut) {
        metaOut << "{\n"
                << std::format("  \"minBlockX\": {},\n", bounds.minBlockX)
                << std::format("  \"minBlockZ\": {},\n", bounds.minBlockZ)
                << std::format("  \"maxBlockX\": {},\n", bounds.maxBlockX)
                << std::format("  \"maxBlockZ\": {},\n", bounds.maxBlockZ)
                << std::format("  \"pixelsPerBlock\": {},\n", scale)
                << std::format("  \"width\": {},\n", totalW)
                << std::format("  \"height\": {},\n", totalH)
                << std::format("  \"tileSize\": {},\n", tileSize)
                << std::format("  \"tilesX\": {},\n", tilesX)
                << std::format("  \"tilesZ\": {},\n", tilesZ)
                << "  \"tiles\": [\n";
        for (size_t i = 0; i < writtenMeta.size(); ++i) {
            const auto& m = writtenMeta[i];
            metaOut << std::format(
                "    {{\"tx\": {}, \"tz\": {}, \"minX\": {}, \"minZ\": {}, \"width\": {}, \"height\": {}, \"file\": \"tiles/{}\"}}{}\n",
                m.tx, m.tz, m.minX, m.minZ, m.width, m.height, m.filename,
                (i + 1 < writtenMeta.size()) ? "," : ""
            );
        }
        metaOut << "  ]\n}\n";
    }

    if (onProgress) {
        onProgress(totalTiles, totalTiles, "Tiled PNG export complete");
    }
    res.ok = true;
    return res;
}

ExportResult stitchTiledPng(
    const std::filesystem::path& tiledDir,
    const std::filesystem::path& outputPng,
    const ProgressCallback& onProgress,
    const std::atomic<bool>* cancelFlag
) {
    ExportResult res;
    const std::filesystem::path metaPath = tiledDir / "tiles_meta.json";
    std::ifstream metaIn(metaPath);
    if (!metaIn) {
        res.error = std::format("failed to open {}", metaPath.string());
        return res;
    }
    std::string json((std::istreambuf_iterator<char>(metaIn)), std::istreambuf_iterator<char>());

    auto extractInt = [&](const std::string& key, int64_t& out) -> bool {
        std::regex re("\"" + key + "\"\\s*:\\s*(-?\\d+)");
        std::smatch m;
        if (std::regex_search(json, m, re)) {
            out = std::stoll(m[1].str());
            return true;
        }
        return false;
    };

    int64_t totalW = 0, totalH = 0, tileSize = 0, tilesX = 0, tilesZ = 0;
    if (!extractInt("width", totalW) || !extractInt("height", totalH) ||
        !extractInt("tileSize", tileSize) || !extractInt("tilesX", tilesX) ||
        !extractInt("tilesZ", tilesZ)) {
        res.error = std::format("invalid or incomplete tiles_meta.json in {}", tiledDir.string());
        return res;
    }
    if (totalW <= 0 || totalH <= 0 || tileSize <= 0 || tilesX <= 0 || tilesZ <= 0) {
        res.error = "invalid dimensions in tiles_meta.json";
        return res;
    }

    struct TileEntry {
        int tx = 0;
        int tz = 0;
        int w = 0;
        int h = 0;
        std::string file;
    };
    std::unordered_map<int64_t, TileEntry> tileMap;
    std::regex tileRe(R"RE(\{\s*"tx"\s*:\s*(\d+)\s*,\s*"tz"\s*:\s*(\d+)\s*,[^}]*"width"\s*:\s*(\d+)\s*,\s*"height"\s*:\s*(\d+)\s*,\s*"file"\s*:\s*"([^"]+)")RE");
    for (std::sregex_iterator it(json.begin(), json.end(), tileRe), end; it != end; ++it) {
        TileEntry te;
        te.tx = std::stoi((*it)[1].str());
        te.tz = std::stoi((*it)[2].str());
        te.w = std::stoi((*it)[3].str());
        te.h = std::stoi((*it)[4].str());
        te.file = (*it)[5].str();
        int64_t key = (static_cast<int64_t>(te.tz) << 32) | static_cast<uint32_t>(te.tx);
        tileMap[key] = std::move(te);
    }

    StreamingPngWriter writer;
    auto openRes = writer.open(outputPng, static_cast<int>(totalW), static_cast<int>(totalH));
    if (!openRes.ok) {
        res.error = openRes.error;
        return res;
    }

    std::vector<uint8_t> scanline(static_cast<size_t>(totalW) * 4, 0);

    for (int tz = 0; tz < tilesZ; ++tz) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            res.error = "stitch cancelled by user";
            return res;
        }
        if (onProgress) {
            onProgress(tz, static_cast<int>(tilesZ), std::format("Stitching tile row {}/{}", tz + 1, tilesZ));
        }

        const int rowHeight = static_cast<int>(std::min<int64_t>(tileSize, totalH - static_cast<int64_t>(tz) * tileSize));
        std::vector<std::unique_ptr<StreamingPngReader>> readers(static_cast<size_t>(tilesX));
        std::vector<int> readerWidths(static_cast<size_t>(tilesX), 0);

        for (int tx = 0; tx < tilesX; ++tx) {
            int64_t key = (static_cast<int64_t>(tz) << 32) | static_cast<uint32_t>(tx);
            auto it = tileMap.find(key);
            if (it == tileMap.end()) continue;

            auto reader = std::make_unique<StreamingPngReader>();
            int rw = 0, rh = 0;
            auto rres = reader->open(tiledDir / it->second.file, rw, rh);
            if (!rres.ok) {
                res.warnings.push_back(rres.error);
                continue;
            }
            if (rh != rowHeight) {
                res.warnings.push_back(std::format("tile {} height mismatch ({} != {})", it->second.file, rh, rowHeight));
                continue;
            }
            readerWidths[static_cast<size_t>(tx)] = rw;
            readers[static_cast<size_t>(tx)] = std::move(reader);
            res.tilesWritten++;
        }

        for (int y = 0; y < rowHeight; ++y) {
            std::fill(scanline.begin(), scanline.end(), 0);
            for (int tx = 0; tx < tilesX; ++tx) {
                if (!readers[static_cast<size_t>(tx)]) continue;
                const size_t xOff = static_cast<size_t>(tx) * static_cast<size_t>(tileSize) * 4;
                auto rr = readers[static_cast<size_t>(tx)]->readRow(scanline.data() + xOff);
                if (!rr.ok) {
                    res.error = rr.error;
                    return res;
                }
            }
            auto wr = writer.writeRow(scanline);
            if (!wr.ok) {
                res.error = wr.error;
                return res;
            }
        }
    }

    auto fin = writer.finish();
    if (!fin.ok) {
        res.error = fin.error;
        return res;
    }

    if (onProgress) {
        onProgress(static_cast<int>(tilesZ), static_cast<int>(tilesZ), "Stitch complete");
    }
    res.ok = true;
    return res;
}

} // namespace xaero_viewer
