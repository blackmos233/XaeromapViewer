#include "xaero_viewer/region_parser.hpp"
#include "xaero_viewer/zip_reader.hpp"

#include <cstring>
#include <format>
#include <stdexcept>

namespace xaero_viewer {

namespace {

class ByteReader {
public:
    ByteReader(std::span<const uint8_t> data, std::string source)
        : data_(data), source_(std::move(source)) {}

    bool atEnd() const { return pos_ >= data_.size(); }
    size_t pos() const { return pos_; }

    uint8_t u8() {
        need(1);
        return data_[pos_++];
    }

    uint16_t u16BE() {
        need(2);
        uint16_t v = (static_cast<uint16_t>(data_[pos_]) << 8) |
                     static_cast<uint16_t>(data_[pos_ + 1]);
        pos_ += 2;
        return v;
    }

    int32_t i32BE() {
        need(4);
        uint32_t v = (static_cast<uint32_t>(data_[pos_]) << 24) |
                     (static_cast<uint32_t>(data_[pos_ + 1]) << 16) |
                     (static_cast<uint32_t>(data_[pos_ + 2]) << 8) |
                     static_cast<uint32_t>(data_[pos_ + 3]);
        pos_ += 4;
        return static_cast<int32_t>(v);
    }

    uint32_t u32BE() {
        return static_cast<uint32_t>(i32BE());
    }

    void skip(size_t n) {
        need(n);
        pos_ += n;
    }

    std::string readMutf8() {
        uint16_t len = u16BE();
        need(len);
        std::string s(reinterpret_cast<const char*>(data_.data() + pos_), len);
        pos_ += len;
        return s;
    }

    void skipNbtPayload(uint8_t tagType, int depth = 0) {
        if (depth > 64) {
            throw std::runtime_error(std::format("{}: NBT nesting depth exceeded at offset {}", source_, pos_));
        }
        switch (tagType) {
            case 0: return;
            case 1: skip(1); return;
            case 2: skip(2); return;
            case 3:
            case 5: skip(4); return;
            case 4:
            case 6: skip(8); return;
            case 7: {
                int32_t n = i32BE();
                if (n < 0) throw std::runtime_error(std::format("{}: negative NBT byte array len at {}", source_, pos_));
                skip(static_cast<size_t>(n));
                return;
            }
            case 8:
                (void)readMutf8();
                return;
            case 9: {
                uint8_t elemType = u8();
                int32_t n = i32BE();
                if (n < 0) throw std::runtime_error(std::format("{}: negative NBT list len at {}", source_, pos_));
                for (int32_t i = 0; i < n; ++i) {
                    skipNbtPayload(elemType, depth + 1);
                }
                return;
            }
            case 10: {
                while (true) {
                    uint8_t t = u8();
                    if (t == 0) break;
                    (void)readMutf8();
                    skipNbtPayload(t, depth + 1);
                }
                return;
            }
            case 11: {
                int32_t n = i32BE();
                if (n < 0) throw std::runtime_error(std::format("{}: negative NBT int array len at {}", source_, pos_));
                skip(static_cast<size_t>(n) * 4);
                return;
            }
            case 12: {
                int32_t n = i32BE();
                if (n < 0) throw std::runtime_error(std::format("{}: negative NBT long array len at {}", source_, pos_));
                skip(static_cast<size_t>(n) * 8);
                return;
            }
            default:
                throw std::runtime_error(std::format("{}: unknown NBT tag type {} at offset {}", source_, tagType, pos_));
        }
    }

    std::string readBlockStateNbtName() {
        uint8_t rootType = u8();
        if (rootType != 10) {
            throw std::runtime_error(std::format("{}: expected TAG_Compound (10), got {} at offset {}", source_, rootType, pos_ - 1));
        }
        (void)readMutf8(); // root tag name
        std::string blockName = "minecraft:air";
        while (true) {
            uint8_t t = u8();
            if (t == 0) break;
            std::string key = readMutf8();
            if (key == "Name" && t == 8) {
                blockName = readMutf8();
            } else {
                skipNbtPayload(t, 1);
            }
        }
        return blockName;
    }

private:
    void need(size_t n) const {
        if (n > data_.size() - pos_) {
            throw std::runtime_error(std::format("{}: unexpected EOF at offset {} (needed {} bytes, remaining {})",
                                                 source_, pos_, n, data_.size() - pos_));
        }
    }

    std::span<const uint8_t> data_;
    std::string source_;
    size_t pos_ = 0;
};

constexpr uint32_t kNotGrass = 1U << 0;
constexpr uint32_t kHasOverlays = 1U << 1;
constexpr uint32_t kHeightAsByte = 1U << 6;
constexpr uint32_t kHasBiome = 1U << 20;
constexpr uint32_t kStateNew = 1U << 21;
constexpr uint32_t kBiomeNew = 1U << 22;
constexpr uint32_t kBiomeAsInt = 1U << 23;
constexpr uint32_t kTopHeight = 1U << 24;

constexpr uint32_t kOvNotWater = 1U << 0;
constexpr uint32_t kOvCustomColor = 1U << 2;
constexpr uint32_t kOvHasOpacity = 1U << 3;
constexpr uint32_t kOvStateNew = 1U << 10;

} // namespace

RegionParseResult parseRegionBytes(std::span<const uint8_t> data, const std::string& sourceName) {
    RegionParseResult res;
    try {
        ByteReader r(data, sourceName);
        if (r.atEnd()) {
            res.error = std::format("{}: empty region data", sourceName);
            return res;
        }

        uint8_t magic = r.u8();
        if (magic != 0xFF) {
            res.error = std::format("{}: unversioned/pre-1.13 region format (header 0x{:02X}) is not supported",
                                    sourceName, magic);
            return res;
        }

        uint32_t version = r.u32BE();
        uint16_t major = static_cast<uint16_t>(version >> 16);
        uint16_t minor = static_cast<uint16_t>(version & 0xFFFF);
        if (major != 6 || minor != 8) {
            res.error = std::format("{}: unsupported region format version {}.{} (expected 6.8)",
                                    sourceName, major, minor);
            return res;
        }

        RegionData& reg = res.region;
        reg.majorVersion = major;
        reg.minorVersion = minor;
        reg.pixels.resize(static_cast<size_t>(RegionData::kWidth) * RegionData::kHeight);

        // Index 0 in statePalette is implicit grass_block when NOT_GRASS == 0?
        // Wait: Xaero's palette indices in the file are 0-based for explicitly added states!
        // So we keep filePalette separate from grass_block, OR reserve index 0 for grass_block and offset file indices by +1!
        // Even cleaner: keep `fileStatePalette` for file indices, and store `grassBlockIdx = 0` in `reg.statePalette`?
        // Actually, let's keep `reg.statePalette` exact (0-based for file), and have `grassStateIdx` added at the end or use UINT32_MAX?
        // Wait: `minecraft:grass_block` may also appear in fileStatePalette. Using `UINT32_MAX` for implicit grass_block is 100% unambiguous!
        constexpr uint32_t kImplicitGrass = UINT32_MAX;

        bool seenTileChunk[64]{};

        while (!r.atEnd()) {
            uint8_t coords = r.u8();
            uint8_t tileZ = coords & 0x0F;
            uint8_t tileX = (coords >> 4) & 0x0F;
            if (tileX >= 8 || tileZ >= 8) {
                res.error = std::format("{}: invalid tileChunk coords ({}, {}) at offset {}",
                                        sourceName, tileX, tileZ, r.pos() - 1);
                return res;
            }
            size_t tcFlat = static_cast<size_t>(tileX) * 8 + tileZ;
            if (seenTileChunk[tcFlat]) {
                res.error = std::format("{}: duplicate tileChunk ({}, {}) at offset {}",
                                        sourceName, tileX, tileZ, r.pos() - 1);
                return res;
            }
            seenTileChunk[tcFlat] = true;
            reg.tileChunkCount++;

            for (int t = 0; t < 16; ++t) {
                int32_t firstParams = r.i32BE();
                if (firstParams == -1) {
                    continue;
                }
                reg.chunkCount++;
                int chunkX = t >> 2;
                int chunkZ = t & 3;

                for (int i = 0; i < 256; ++i) {
                    uint32_t params = static_cast<uint32_t>(i == 0 ? firstParams : r.i32BE());
                    int pixelX = i >> 4;
                    int pixelZ = i & 15;

                    int gx = (tileX << 6) | (chunkX << 4) | pixelX;
                    int gz = (tileZ << 6) | (chunkZ << 4) | pixelZ;

                    PixelRecord px{};
                    px.populated = true;
                    px.light = static_cast<uint8_t>((params >> 8) & 0x0F);

                    if (params & kNotGrass) {
                        if (params & kStateNew) {
                            px.stateIdx = static_cast<uint32_t>(reg.statePalette.size());
                            reg.statePalette.push_back(r.readBlockStateNbtName());
                        } else {
                            int32_t idx = r.i32BE();
                            if (idx < 0 || static_cast<size_t>(idx) >= reg.statePalette.size()) {
                                res.error = std::format("{}: state palette index {} out of range (size {})",
                                                        sourceName, idx, reg.statePalette.size());
                                return res;
                            }
                            px.stateIdx = static_cast<uint32_t>(idx);
                        }
                    } else {
                        px.stateIdx = kImplicitGrass;
                    }

                    if (params & kHeightAsByte) {
                        px.height = static_cast<int16_t>(r.u8());
                    } else {
                        uint16_t h = static_cast<uint16_t>(((params >> 12) & 0xFFU) | (((params >> 25) & 0x0FU) << 8));
                        if (h & 0x0800U) {
                            h |= 0xF000U;
                        }
                        px.height = static_cast<int16_t>(h);
                    }

                    if (params & kTopHeight) {
                        (void)r.u8();
                    }

                    if (params & kHasOverlays) {
                        uint8_t ovCount = r.u8();
                        px.overlayStart = static_cast<uint32_t>(reg.overlays.size());
                        px.overlayCount = ovCount;
                        for (uint8_t oi = 0; oi < ovCount; ++oi) {
                            uint32_t op = r.u32BE();
                            OverlayRecord ov{};
                            ov.light = static_cast<uint8_t>((op >> 4) & 0x0F);
                            ov.isWater = (op & kOvNotWater) == 0;
                            if (op & kOvHasOpacity) {
                                ov.opacity = static_cast<uint8_t>((op >> 11) & 0x0F);
                            }
                            if (!ov.isWater) {
                                if (op & kOvStateNew) {
                                    ov.stateIdx = static_cast<uint32_t>(reg.statePalette.size());
                                    reg.statePalette.push_back(r.readBlockStateNbtName());
                                } else {
                                    int32_t idx = r.i32BE();
                                    if (idx < 0 || static_cast<size_t>(idx) >= reg.statePalette.size()) {
                                        res.error = std::format("{}: overlay state palette index {} out of range (size {})",
                                                                sourceName, idx, reg.statePalette.size());
                                        return res;
                                    }
                                    ov.stateIdx = static_cast<uint32_t>(idx);
                                }
                            }
                            if (op & kOvCustomColor) {
                                ov.hasCustomColor = true;
                                ov.customColor = r.u32BE();
                            }
                            reg.overlays.push_back(ov);
                        }
                    }

                    if (params & kHasBiome) {
                        if (params & kBiomeNew) {
                            px.biomeIdx = static_cast<int32_t>(reg.biomePalette.size());
                            if (params & kBiomeAsInt) {
                                int32_t bid = r.i32BE();
                                reg.biomePalette.push_back(std::format("biome_id:{}", bid));
                            } else {
                                reg.biomePalette.push_back(r.readMutf8());
                            }
                        } else {
                            int32_t idx = r.i32BE();
                            if (idx < 0 || static_cast<size_t>(idx) >= reg.biomePalette.size()) {
                                res.error = std::format("{}: biome palette index {} out of range (size {})",
                                                        sourceName, idx, reg.biomePalette.size());
                                return res;
                            }
                            px.biomeIdx = idx;
                        }
                    }

                    reg.pixels[static_cast<size_t>(gz) * RegionData::kWidth + static_cast<size_t>(gx)] = px;
                    reg.populatedPixelCount++;
                }

                // Tile footer: interpretationVersion (u8), caveStart (i32), caveDepth (u8)
                (void)r.u8();
                (void)r.i32BE();
                (void)r.u8();
            }
        }

        // Append implicit grass_block at the end and remap kImplicitGrass
        uint32_t grassIdx = static_cast<uint32_t>(reg.statePalette.size());
        reg.statePalette.push_back("minecraft:grass_block");
        for (auto& px : reg.pixels) {
            if (px.populated && px.stateIdx == kImplicitGrass) {
                px.stateIdx = grassIdx;
            }
        }

        res.ok = true;
        return res;
    } catch (const std::exception& e) {
        res.error = std::format("parse failed in {}: {}", sourceName, e.what());
        return res;
    }
}

RegionParseResult loadRegionFromZip(const std::filesystem::path& zipPath) {
    ZipReadResult zres = readZipEntry(zipPath, "region.xaero");
    if (!zres.ok) {
        RegionParseResult r;
        r.error = zres.error;
        return r;
    }
    return parseRegionBytes(zres.data, zipPath.filename().string());
}

} // namespace xaero_viewer
