#include "xaero_viewer/map_scanner.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <limits>
#include <map>

namespace xaero_viewer {

bool parseRegionFilename(const std::string& filename, int32_t& outX, int32_t& outZ) {
    if (filename.size() < 7 || !filename.ends_with(".zip")) {
        return false;
    }
    std::string_view stem(filename.data(), filename.size() - 4);
    size_t underscore = stem.find('_');
    if (underscore == std::string_view::npos || underscore == 0 || underscore + 1 >= stem.size()) {
        return false;
    }
    // Reject extra underscores
    if (stem.find('_', underscore + 1) != std::string_view::npos) {
        return false;
    }

    int32_t rx = 0;
    int32_t rz = 0;
    auto r1 = std::from_chars(stem.data(), stem.data() + underscore, rx);
    if (r1.ec != std::errc{} || r1.ptr != stem.data() + underscore) {
        return false;
    }
    auto r2 = std::from_chars(stem.data() + underscore + 1, stem.data() + stem.size(), rz);
    if (r2.ec != std::errc{} || r2.ptr != stem.data() + stem.size()) {
        return false;
    }

    outX = rx;
    outZ = rz;
    return true;
}

namespace {

bool isIgnoredDirName(const std::string& name) {
    return name == "cache" || name.starts_with("cache_") || name == ".git";
}

void collectLayersRecursive(
    const std::filesystem::path& rootPath,
    const std::filesystem::path& currentDir,
    int depth,
    std::vector<MapLayerInfo>& outLayers,
    std::vector<std::string>& warnings
) {
    if (depth > 5) return;

    std::error_code ec;
    std::vector<RegionFileInfo> foundRegions;
    std::vector<std::filesystem::path> subDirs;

    for (const auto& entry : std::filesystem::directory_iterator(currentDir, ec)) {
        if (ec) {
            warnings.push_back(std::format("error reading directory {}: {}", currentDir.string(), ec.message()));
            break;
        }
        std::string fname = entry.path().filename().string();
        if (entry.is_directory(ec)) {
            if (!isIgnoredDirName(fname)) {
                subDirs.push_back(entry.path());
            }
        } else if (entry.is_regular_file(ec)) {
            int32_t rx = 0, rz = 0;
            if (parseRegionFilename(fname, rx, rz)) {
                uint64_t fsize = entry.file_size(ec);
                if (ec) fsize = 0;
                foundRegions.push_back({rx, rz, entry.path(), fsize});
            }
        }
    }

    if (!foundRegions.empty()) {
        MapLayerInfo layer;
        layer.layerPath = currentDir;
        std::filesystem::path rel = std::filesystem::relative(currentDir, rootPath, ec);
        std::vector<std::string> parts;
        if (!ec && rel != ".") {
            for (const auto& p : rel) {
                parts.push_back(p.string());
            }
        }

        if (parts.size() >= 3) {
            layer.serverName = parts[0];
            layer.dimensionName = parts[1];
            layer.layerName = parts[2];
            for (size_t i = 3; i < parts.size(); ++i) {
                layer.layerName += "/" + parts[i];
            }
        } else if (parts.size() == 2) {
            layer.serverName = rootPath.filename().string();
            layer.dimensionName = parts[0];
            layer.layerName = parts[1];
        } else if (parts.size() == 1) {
            layer.serverName = rootPath.parent_path().filename().string();
            layer.dimensionName = rootPath.filename().string();
            layer.layerName = parts[0];
        } else {
            layer.serverName = currentDir.parent_path().parent_path().filename().string();
            layer.dimensionName = currentDir.parent_path().filename().string();
            layer.layerName = currentDir.filename().string();
        }

        std::sort(foundRegions.begin(), foundRegions.end(), [](const RegionFileInfo& a, const RegionFileInfo& b) {
            if (a.regionZ != b.regionZ) return a.regionZ < b.regionZ;
            return a.regionX < b.regionX;
        });

        int32_t minX = std::numeric_limits<int32_t>::max();
        int32_t maxX = std::numeric_limits<int32_t>::min();
        int32_t minZ = std::numeric_limits<int32_t>::max();
        int32_t maxZ = std::numeric_limits<int32_t>::min();
        for (const auto& r : foundRegions) {
            minX = std::min(minX, r.regionX);
            maxX = std::max(maxX, r.regionX);
            minZ = std::min(minZ, r.regionZ);
            maxZ = std::max(maxZ, r.regionZ);
        }
        layer.minRegionX = minX;
        layer.maxRegionX = maxX;
        layer.minRegionZ = minZ;
        layer.maxRegionZ = maxZ;
        layer.isCaveLayer = (layer.layerName.find("/caves") != std::string::npos ||
                             layer.layerName.starts_with("caves"));
        layer.regions = std::move(foundRegions);

        outLayers.push_back(std::move(layer));
    }

    std::sort(subDirs.begin(), subDirs.end());
    for (const auto& sub : subDirs) {
        collectLayersRecursive(rootPath, sub, depth + 1, outLayers, warnings);
    }
}

} // namespace

ScanResult scanXaeroDirectory(const std::filesystem::path& rootPath) {
    ScanResult res;
    std::error_code ec;
    if (!std::filesystem::exists(rootPath, ec) || !std::filesystem::is_directory(rootPath, ec)) {
        res.error = std::format("directory does not exist: {}", rootPath.string());
        return res;
    }

    const std::string dirName = rootPath.filename().string();
    if (dirName == "xaero" || dirName == "minimap" ||
        (std::filesystem::exists(rootPath / "world-map", ec) && std::filesystem::exists(rootPath / "minimap", ec))) {
        res.error = "XAERO_ROOT_SELECTED";
        return res;
    }

    collectLayersRecursive(rootPath, rootPath, 0, res.layers, res.warnings);
    if (res.layers.empty()) {
        res.error = std::format("no Xaero region ZIP files (e.g. 0_0.zip) found under {}", rootPath.string());
        return res;
    }

    res.ok = true;
    return res;
}

} // namespace xaero_viewer
