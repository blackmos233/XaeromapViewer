#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace xaero_viewer {

struct OverlayRecord {
    uint32_t stateIdx = 0;       // index into RegionData::statePalette (0 = default water if isWater)
    uint32_t customColor = 0;
    uint8_t light = 15;
    uint8_t opacity = 0;
    bool isWater = false;
    bool hasCustomColor = false;
};

struct PixelRecord {
    uint32_t stateIdx = 0;
    int32_t biomeIdx = -1;
    uint32_t overlayStart = 0;
    int16_t height = 0;
    uint8_t light = 15;
    uint8_t overlayCount = 0;
    bool populated = false;
};

struct RegionData {
    static constexpr int kWidth = 512;
    static constexpr int kHeight = 512;

    uint16_t majorVersion = 0;
    uint16_t minorVersion = 0;
    size_t tileChunkCount = 0;
    size_t chunkCount = 0;
    size_t populatedPixelCount = 0;

    std::vector<std::string> statePalette;
    std::vector<std::string> biomePalette;
    std::vector<OverlayRecord> overlays;
    std::vector<PixelRecord> pixels; // 512 * 512, indexed as [z * 512 + x]

    const PixelRecord& at(int x, int z) const {
        return pixels[static_cast<size_t>(z) * kWidth + static_cast<size_t>(x)];
    }
};

struct RegionParseResult {
    bool ok = false;
    RegionData region;
    std::string error;
};

RegionParseResult parseRegionBytes(
    std::span<const uint8_t> data,
    const std::string& sourceName = "region.xaero"
);

RegionParseResult loadRegionFromZip(const std::filesystem::path& zipPath);

} // namespace xaero_viewer
