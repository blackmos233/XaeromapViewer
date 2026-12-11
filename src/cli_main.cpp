#include "xaero_viewer/map_exporter.hpp"
#include "xaero_viewer/map_scanner.hpp"
#include "xaero_viewer/png_writer.hpp"
#include "xaero_viewer/region_parser.hpp"
#include "xaero_viewer/region_renderer.hpp"
#include "xaero_viewer/tile_cache.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

void printUsage() {
    std::cout << "Usage:\n"
              << "  xaero_cli single <input.zip> <output.png> [--scale 1|4|8|16]\n"
              << "  xaero_cli scan <xaero_dir>\n"
              << "  xaero_cli export <xaero_dir> <output_path> [--mode single|tiled] [--dim <substr>] [--tile-size <px>] [--scale 1|4|8|16]\n"
              << "  xaero_cli stitch <tiled_dir> <output.png>\n";
}

int runSingle(const std::filesystem::path& inputPath, const std::filesystem::path& outputPath, int scale) {
    const auto t0 = std::chrono::steady_clock::now();
    auto parseRes = xaero_viewer::loadRegionFromZip(inputPath);
    if (!parseRes.ok) {
        std::cerr << "ERROR: " << parseRes.error << "\n";
        return 1;
    }

    const auto t1 = std::chrono::steady_clock::now();
    const auto& reg = parseRes.region;
    std::cout << "Parsed: " << inputPath.string() << "\n"
              << "  Version: " << reg.majorVersion << "." << reg.minorVersion << "\n"
              << "  TileChunks: " << reg.tileChunkCount << ", Chunks: " << reg.chunkCount
              << ", Populated Pixels: " << reg.populatedPixelCount << "/262144\n"
              << "  State Palette: " << reg.statePalette.size()
              << ", Biome Palette: " << reg.biomePalette.size()
              << ", Overlays: " << reg.overlays.size() << "\n";

    xaero_viewer::RenderOptions ropts;
    ropts.pixelsPerBlock = scale;
    const int outDim = 512 * ((scale >= 16) ? 16 : (scale >= 8) ? 8 : (scale >= 4) ? 4 : 1);
    auto rgba = xaero_viewer::renderRegionToRgba(reg, ropts);
    const auto t2 = std::chrono::steady_clock::now();

    auto pngRes = xaero_viewer::writeRgbaPng(outputPath, outDim, outDim, rgba);
    if (!pngRes.ok) {
        std::cerr << "ERROR writing PNG: " << pngRes.error << "\n";
        return 1;
    }
    const auto t3 = std::chrono::steady_clock::now();

    auto parseMs = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
    auto renderMs = std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count();
    auto pngMs = std::chrono::duration_cast<std::chrono::milliseconds>(t3 - t2).count();
    std::cout << "Exported: " << outputPath.string() << " (" << outDim << "x" << outDim << " RGBA)\n"
              << "  Timings: parse=" << parseMs << "ms, render=" << renderMs << "ms, png=" << pngMs << "ms\n";
    return 0;
}

int runScan(const std::filesystem::path& dir) {
    auto scan = xaero_viewer::scanXaeroDirectory(dir);
    if (!scan.ok) {
        std::cerr << "ERROR: " << scan.error << "\n";
        return 1;
    }
    std::cout << "Discovered " << scan.layers.size() << " map layer(s):\n";
    for (size_t i = 0; i < scan.layers.size(); ++i) {
        const auto& l = scan.layers[i];
        std::cout << "  [" << i << "] " << l.serverName << " / " << l.dimensionName << " / " << l.layerName
                  << " | regions=" << l.regions.size()
                  << " | regionBounds=[" << l.minRegionX << ".." << l.maxRegionX
                  << ", " << l.minRegionZ << ".." << l.maxRegionZ << "]\n";
    }
    return 0;
}

int runExport(int argc, char** argv) {
    if (argc < 4) {
        printUsage();
        return 1;
    }
    std::filesystem::path dir = argv[2];
    std::filesystem::path out = argv[3];
    std::string mode = "single";
    std::string dimFilter;
    int tileSize = 2048;
    int scale = 1;

    for (int i = 4; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--mode" && i + 1 < argc) mode = argv[++i];
        else if (arg == "--dim" && i + 1 < argc) dimFilter = argv[++i];
        else if (arg == "--tile-size" && i + 1 < argc) tileSize = std::stoi(argv[++i]);
        else if (arg == "--scale" && i + 1 < argc) scale = std::stoi(argv[++i]);
    }

    auto scan = xaero_viewer::scanXaeroDirectory(dir);
    if (!scan.ok) {
        std::cerr << "ERROR: " << scan.error << "\n";
        return 1;
    }

    const xaero_viewer::MapLayerInfo* chosen = &scan.layers[0];
    if (!dimFilter.empty()) {
        bool matched = false;
        for (const auto& l : scan.layers) {
            if (l.dimensionName.find(dimFilter) != std::string::npos ||
                l.layerName.find(dimFilter) != std::string::npos) {
                chosen = &l;
                matched = true;
                break;
            }
        }
        if (!matched) {
            std::cerr << "ERROR: no layer matched --dim '" << dimFilter << "'\n";
            return 1;
        }
    }

    auto bounds = xaero_viewer::boundsFromLayer(*chosen);
    std::cout << "Exporting layer: " << chosen->serverName << " / " << chosen->dimensionName
              << " / " << chosen->layerName << " (" << bounds.width() << "x" << bounds.height()
              << " px, " << chosen->regions.size() << " regions)\n";

    xaero_viewer::RegionTileCache cache("cache", 32);
    xaero_viewer::ExportOptions opts;
    opts.tileSize = tileSize;
    opts.renderOptions.pixelsPerBlock = scale;

    auto progress = [](int done, int total, const std::string& msg) {
        std::cout << "  [" << done << "/" << total << "] " << msg << "\n";
    };

    xaero_viewer::ExportResult res;
    if (mode == "tiled") {
        res = xaero_viewer::exportTiledPng(*chosen, bounds, out, cache, opts, progress);
    } else {
        res = xaero_viewer::exportSinglePng(*chosen, bounds, out, cache, opts, progress);
    }

    if (!res.ok) {
        std::cerr << "EXPORT ERROR: " << res.error << "\n";
        return 1;
    }
    std::cout << "Export succeeded! tilesWritten=" << res.tilesWritten
              << ", regionsProcessed=" << res.regionsProcessed
              << ", warnings=" << res.warnings.size() << "\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        printUsage();
        return 1;
    }
    std::string cmd = argv[1];
    if (cmd == "single") {
        std::filesystem::path in = (argc >= 3) ? argv[2] : "sample/0_0.zip";
        std::filesystem::path out = (argc >= 4) ? argv[3] : "output/0_0.png";
        int scale = 1;
        for (int i = 4; i < argc; ++i) {
            if (std::string(argv[i]) == "--scale" && i + 1 < argc) {
                scale = std::stoi(argv[++i]);
            }
        }
        return runSingle(in, out, scale);
    }
    if (cmd == "scan" && argc >= 3) {
        return runScan(argv[2]);
    }
    if (cmd == "export") {
        return runExport(argc, argv);
    }
    if (cmd == "stitch" && argc >= 4) {
        auto progress = [](int done, int total, const std::string& msg) {
            std::cout << "  [" << done << "/" << total << "] " << msg << "\n";
        };
        auto sres = xaero_viewer::stitchTiledPng(argv[2], argv[3], progress);
        if (!sres.ok) {
            std::cerr << "STITCH ERROR: " << sres.error << "\n";
            return 1;
        }
        std::cout << "Stitched " << sres.tilesWritten << " tiles -> " << argv[3] << "\n";
        return 0;
    }
    if (cmd.ends_with(".zip")) {
        std::filesystem::path out = (argc >= 3) ? argv[2] : "output/0_0.png";
        return runSingle(cmd, out, 1);
    }
    printUsage();
    return 1;
}
