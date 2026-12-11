#pragma once

#include "xaero_viewer/mc_colors_data.hpp"

#include <cstdint>
#include <string_view>

namespace xaero_viewer {

struct Rgba8 {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 0;
};

BlockColorEntry resolveBlockColor(std::string_view blockName);
BiomeColorEntry resolveBiomeColor(std::string_view biomeName);
Rgba8 applyBiomeTint(BlockColorEntry block, const BiomeColorEntry& biome);

} // namespace xaero_viewer
