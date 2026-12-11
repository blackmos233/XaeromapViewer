#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace xaero_viewer {

struct BlockTexture16 {
    // 16x16 RGBA8 pixels (row-major: y * 16 + x)
    std::array<uint8_t, 16 * 16 * 4> rgba{};
};

class BlockTextureAtlas {
public:
    static const BlockTextureAtlas& instance();

    bool loaded() const { return loaded_; }
    size_t size() const { return textures_.size(); }

    // Returns pointer to 16x16 RGBA texture if found, or nullptr if not in atlas.
    const BlockTexture16* find(std::string_view blockName) const;

private:
    BlockTextureAtlas();
    bool tryLoadFrom(const std::filesystem::path& path);

    bool loaded_ = false;
    std::unordered_map<std::string, BlockTexture16> textures_;
};

} // namespace xaero_viewer
