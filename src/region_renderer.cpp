#include "xaero_viewer/region_renderer.hpp"

#include <algorithm>
#include <cmath>

namespace xaero_viewer {

namespace {

uint8_t clampByte(float v) {
    return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
}

int sanitizeScale(int s) {
    if (s >= 16) return 16;
    if (s >= 8) return 8;
    if (s >= 4) return 4;
    return 1;
}

float proceduralTexFactor(int tx, int ty, uint32_t seed) {
    uint32_t h = seed ^ (static_cast<uint32_t>(tx) * 73856093U) ^ (static_cast<uint32_t>(ty) * 19349663U);
    h = (h ^ (h >> 13)) * 1274126177U;
    int delta = static_cast<int>((h >> 24) & 0x0F) - 7;
    return 1.0f + static_cast<float>(delta) * 0.008f;
}

} // namespace

PreparedRegionRender prepareRegionRender(const RegionData& region) {
    PreparedRegionRender prep;
    const auto& atlas = BlockTextureAtlas::instance();

    prep.stateColors.reserve(region.statePalette.size());
    prep.stateTextures.reserve(region.statePalette.size());
    for (const auto& name : region.statePalette) {
        prep.stateColors.push_back(resolveBlockColor(name));
        prep.stateTextures.push_back(atlas.loaded() ? atlas.find(name) : nullptr);
    }

    prep.biomeColors.reserve(region.biomePalette.size());
    for (const auto& bname : region.biomePalette) {
        prep.biomeColors.push_back(resolveBiomeColor(bname));
    }

    prep.defaultBiome = resolveBiomeColor("minecraft:plains");
    prep.waterColor = resolveBlockColor("minecraft:water");
    prep.waterTexture = atlas.loaded() ? atlas.find("minecraft:water") : nullptr;
    return prep;
}

void renderRegionScanline(
    const RegionData& region,
    const PreparedRegionRender& prep,
    int blockZ,
    int subZ,
    int xStartBlock,
    int xEndBlock,
    uint8_t* dstRgba,
    const RenderOptions& options
) {
    if (region.pixels.size() != static_cast<size_t>(RegionData::kWidth) * RegionData::kHeight) {
        return;
    }

    const int scale = sanitizeScale(options.pixelsPerBlock);
    const int texY = (subZ * 16) / scale;

    for (int x = xStartBlock; x <= xEndBlock; ++x) {
        const PixelRecord& px = region.at(x, blockZ);
        if (!px.populated) {
            dstRgba += static_cast<size_t>(scale) * 4;
            continue;
        }

        const BiomeColorEntry& biome = (options.enableBiomeTint &&
                                        px.biomeIdx >= 0 &&
                                        static_cast<size_t>(px.biomeIdx) < prep.biomeColors.size())
                                           ? prep.biomeColors[static_cast<size_t>(px.biomeIdx)]
                                           : prep.defaultBiome;

        const BlockColorEntry baseEntry = (px.stateIdx < prep.stateColors.size())
                                              ? prep.stateColors[px.stateIdx]
                                              : BlockColorEntry{130, 130, 130, 255, TintType::None};
        const BlockTexture16* baseTex = (scale > 1 && px.stateIdx < prep.stateTextures.size())
                                            ? prep.stateTextures[px.stateIdx]
                                            : nullptr;

        float shade = 1.0f;
        if (options.enableHeightShading) {
            int diffSum = 0;
            int count = 0;
            if (blockZ > 0 && region.at(x, blockZ - 1).populated) {
                diffSum += (px.height - region.at(x, blockZ - 1).height);
                count++;
            }
            if (x > 0 && region.at(x - 1, blockZ).populated) {
                diffSum += (px.height - region.at(x - 1, blockZ).height);
                count++;
            }
            if (count > 0) {
                float avgDiff = static_cast<float>(diffSum) / static_cast<float>(count);
                shade += std::clamp(avgDiff * 0.08f, -0.25f, 0.22f);
            }
        }
        if (options.enableLighting) {
            float lightFactor = 0.55f + 0.45f * (static_cast<float>(px.light) / 15.0f);
            shade *= lightFactor;
        }

        for (int sx = 0; sx < scale; ++sx) {
            const int texX = (sx * 16) / scale;
            const size_t texOff = (static_cast<size_t>(texY) * 16 + static_cast<size_t>(texX)) * 4;

            BlockColorEntry sampleEntry = baseEntry;
            if (scale > 1) {
                if (baseTex && baseTex->rgba[texOff + 3] > 10) {
                    sampleEntry.r = baseTex->rgba[texOff + 0];
                    sampleEntry.g = baseTex->rgba[texOff + 1];
                    sampleEntry.b = baseTex->rgba[texOff + 2];
                } else if (!baseTex) {
                    float f = proceduralTexFactor(texX, texY, px.stateIdx);
                    sampleEntry.r = clampByte(sampleEntry.r * f);
                    sampleEntry.g = clampByte(sampleEntry.g * f);
                    sampleEntry.b = clampByte(sampleEntry.b * f);
                }
            }

            Rgba8 color = options.enableBiomeTint
                              ? applyBiomeTint(sampleEntry, biome)
                              : Rgba8{sampleEntry.r, sampleEntry.g, sampleEntry.b, sampleEntry.a};

            float r = static_cast<float>(color.r);
            float g = static_cast<float>(color.g);
            float b = static_cast<float>(color.b);

            if (options.enableOverlays && px.overlayCount > 0) {
                for (uint8_t oi = 0; oi < px.overlayCount; ++oi) {
                    const size_t ovIdx = static_cast<size_t>(px.overlayStart) + oi;
                    if (ovIdx >= region.overlays.size()) break;
                    const OverlayRecord& ov = region.overlays[ovIdx];

                    Rgba8 ovColor{};
                    if (ov.hasCustomColor) {
                        uint8_t ca = static_cast<uint8_t>((ov.customColor >> 24) & 0xFFU);
                        ovColor.r = static_cast<uint8_t>((ov.customColor >> 16) & 0xFFU);
                        ovColor.g = static_cast<uint8_t>((ov.customColor >> 8) & 0xFFU);
                        ovColor.b = static_cast<uint8_t>(ov.customColor & 0xFFU);
                        ovColor.a = (ca > 0) ? ca : 160;
                    } else if (ov.isWater) {
                        BlockColorEntry we = prep.waterColor;
                        if (scale > 1 && prep.waterTexture) {
                            we.r = prep.waterTexture->rgba[texOff + 0];
                            we.g = prep.waterTexture->rgba[texOff + 1];
                            we.b = prep.waterTexture->rgba[texOff + 2];
                        }
                        ovColor = options.enableBiomeTint
                                      ? applyBiomeTint(we, biome)
                                      : Rgba8{we.r, we.g, we.b, we.a};
                    } else if (ov.stateIdx < prep.stateColors.size()) {
                        BlockColorEntry ovEntry = prep.stateColors[ov.stateIdx];
                        if (scale > 1 && prep.stateTextures[ov.stateIdx] &&
                            prep.stateTextures[ov.stateIdx]->rgba[texOff + 3] > 10) {
                            const auto* ot = prep.stateTextures[ov.stateIdx];
                            ovEntry.r = ot->rgba[texOff + 0];
                            ovEntry.g = ot->rgba[texOff + 1];
                            ovEntry.b = ot->rgba[texOff + 2];
                        }
                        ovColor = options.enableBiomeTint
                                      ? applyBiomeTint(ovEntry, biome)
                                      : Rgba8{ovEntry.r, ovEntry.g, ovEntry.b, ovEntry.a};
                    } else {
                        continue;
                    }

                    float alpha = static_cast<float>(ovColor.a) / 255.0f;
                    if (ov.opacity > 0 && ov.opacity <= 15) {
                        alpha = std::clamp(alpha * (0.4f + 0.6f * (static_cast<float>(ov.opacity) / 15.0f)), 0.1f, 0.95f);
                    }
                    r = r * (1.0f - alpha) + static_cast<float>(ovColor.r) * alpha;
                    g = g * (1.0f - alpha) + static_cast<float>(ovColor.g) * alpha;
                    b = b * (1.0f - alpha) + static_cast<float>(ovColor.b) * alpha;
                }
            }

            dstRgba[0] = clampByte(r * shade);
            dstRgba[1] = clampByte(g * shade);
            dstRgba[2] = clampByte(b * shade);
            dstRgba[3] = 255;
            dstRgba += 4;
        }
    }
}

std::vector<uint8_t> renderRegionToRgba(
    const RegionData& region,
    const RenderOptions& options
) {
    const int scale = sanitizeScale(options.pixelsPerBlock);
    const int W = RegionData::kWidth * scale;
    const int H = RegionData::kHeight * scale;
    std::vector<uint8_t> rgba(static_cast<size_t>(W) * H * 4, 0);

    if (region.pixels.size() != static_cast<size_t>(RegionData::kWidth) * RegionData::kHeight) {
        return rgba;
    }

    const PreparedRegionRender prep = prepareRegionRender(region);
    for (int bz = 0; bz < RegionData::kHeight; ++bz) {
        for (int sz = 0; sz < scale; ++sz) {
            const int py = bz * scale + sz;
            uint8_t* rowPtr = rgba.data() + static_cast<size_t>(py) * W * 4;
            renderRegionScanline(region, prep, bz, sz, 0, RegionData::kWidth - 1, rowPtr, options);
        }
    }

    return rgba;
}

} // namespace xaero_viewer
