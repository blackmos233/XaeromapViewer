#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace xaero_viewer {

struct RegionFileInfo {
    int32_t regionX = 0;
    int32_t regionZ = 0;
    std::filesystem::path zipPath;
    uint64_t fileSize = 0;
};

struct MapLayerInfo {
    std::string serverName;
    std::string dimensionName;
    std::string layerName; // e.g., "mw$default" or "mw$default/caves/..."
    bool isCaveLayer = false;
    std::filesystem::path layerPath;
    std::vector<RegionFileInfo> regions;
    int32_t minRegionX = 0;
    int32_t maxRegionX = 0;
    int32_t minRegionZ = 0;
    int32_t maxRegionZ = 0;
};

struct ScanResult {
    bool ok = false;
    std::vector<MapLayerInfo> layers;
    std::vector<std::string> warnings;
    std::string error;
};

// Parses a region filename like "-2_13.zip" into (regionX, regionZ).
bool parseRegionFilename(const std::string& filename, int32_t& outX, int32_t& outZ);

// Scans a user-selected Xaero directory (supports world-map root, server folder, dimension folder, or mw$* layer folder).
ScanResult scanXaeroDirectory(const std::filesystem::path& rootPath);

} // namespace xaero_viewer
