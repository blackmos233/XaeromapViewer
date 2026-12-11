#pragma once

#include "xaero_viewer/block_textures.hpp"
#include "xaero_viewer/color_resolver.hpp"
#include "xaero_viewer/region_parser.hpp"

#include <cstdint>
#include <vector>

namespace xaero_viewer {

struct RenderOptions {
    bool enableBiomeTint = true;
    bool enableOverlays = true;
    bool enableHeightShading = true;
    bool enableLighting = true;
    int pixelsPerBlock = 1; // 1 (average color), 4, 8, or 16 (1:1 block texture)
};

struct PreparedRegionRender {
    std::vector<BlockColorEntry> stateColors;
    std::vector<const BlockTexture16*> stateTextures;
    std::vector<BiomeColorEntry> biomeColors;
    BiomeColorEntry defaultBiome{};
    BlockColorEntry waterColor{};
    const BlockTexture16* waterTexture = nullptr;
};

PreparedRegionRender prepareRegionRender(const RegionData& region);

// Renders a single pixel scanline (at block row `blockZ`, sub-pixel row `subZ` in [0, pixelsPerBlock-1])
// for blocks [xStartBlock, xEndBlock] inclusive into `dstRgba` ((xEndBlock - xStartBlock + 1) * pixelsPerBlock * 4 bytes).
void renderRegionScanline(
    const RegionData& region,
    const PreparedRegionRender& prep,
    int blockZ,
    int subZ,
    int xStartBlock,
    int xEndBlock,
    uint8_t* dstRgba,
    const RenderOptions& options
);

// Renders a full region into RGBA8 pixels ((512 * scale) * (512 * scale) * 4 bytes).
std::vector<uint8_t> renderRegionToRgba(
    const RegionData& region,
    const RenderOptions& options = {}
);

} // namespace xaero_viewer
