#include "xaero_viewer/block_textures.hpp"

#include <cstring>
#include <fstream>
#include <vector>

namespace xaero_viewer {

namespace {

uint16_t readU16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

} // namespace

const BlockTextureAtlas& BlockTextureAtlas::instance() {
    static const BlockTextureAtlas atlas;
    return atlas;
}

BlockTextureAtlas::BlockTextureAtlas() {
    const std::filesystem::path candidates[] = {
        "assets/mc_1_20_1_textures.bin",
        "../assets/mc_1_20_1_textures.bin",
        "../../assets/mc_1_20_1_textures.bin",
    };
    for (const auto& c : candidates) {
        if (tryLoadFrom(c)) {
            loaded_ = true;
            break;
        }
    }
}

bool BlockTextureAtlas::tryLoadFrom(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    std::streamoff sizeOff = in.tellg();
    if (sizeOff < 8 || sizeOff > 64 * 1024 * 1024) return false;

    std::vector<uint8_t> buf(static_cast<size_t>(sizeOff));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(buf.data()), sizeOff)) return false;

    if (std::memcmp(buf.data(), "XMT1", 4) != 0) return false;
    uint32_t count = readU32LE(buf.data() + 4);
    textures_.reserve(count);

    size_t pos = 8;
    for (uint32_t i = 0; i < count; ++i) {
        if (pos + 2 > buf.size()) return false;
        uint16_t nameLen = readU16LE(buf.data() + pos);
        pos += 2;
        if (pos + nameLen + 1024 > buf.size()) return false;
        std::string name(reinterpret_cast<const char*>(buf.data() + pos), nameLen);
        pos += nameLen;
        BlockTexture16 tex{};
        std::memcpy(tex.rgba.data(), buf.data() + pos, 1024);
        pos += 1024;
        textures_.emplace(std::move(name), tex);
    }
    return true;
}

const BlockTexture16* BlockTextureAtlas::find(std::string_view blockName) const {
    auto it = textures_.find(std::string(blockName));
    if (it != textures_.end()) {
        return &it->second;
    }
    return nullptr;
}

} // namespace xaero_viewer
