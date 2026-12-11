#pragma once

#include "xaero_viewer/region_renderer.hpp"

#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace xaero_viewer {

struct CachedRegionTile {
    std::shared_ptr<const std::vector<uint8_t>> rgba; // 512 * 512 * 4 bytes
    std::string error;
    bool ok = false;
};

class RegionTileCache {
public:
    static constexpr uint32_t kCacheFormatVersion = 1;

    explicit RegionTileCache(
        std::filesystem::path diskCacheDir = "cache",
        size_t maxMemoryTiles = 64
    );

    void setDiskCacheDir(std::filesystem::path dir);
    void setMaxMemoryTiles(size_t maxTiles);
    void clearMemory();

    // Loads from memory LRU -> disk cache -> ZIP parse+render, storing in disk & memory caches.
    CachedRegionTile getOrRenderRegion(
        const std::filesystem::path& zipPath,
        int32_t regionX,
        int32_t regionZ,
        const RenderOptions& options = {}
    );

private:
    struct MemKey {
        std::string pathKey;
        uint32_t optionsHash;
        bool operator==(const MemKey&) const = default;
    };

    struct MemKeyHash {
        size_t operator()(const MemKey& k) const noexcept;
    };

    struct LruEntry {
        MemKey key;
        std::shared_ptr<const std::vector<uint8_t>> rgba;
    };

    std::filesystem::path diskPathFor(
        const std::filesystem::path& zipPath,
        int32_t regionX,
        int32_t regionZ,
        uint32_t optionsHash
    ) const;

    std::filesystem::path diskCacheDir_;
    size_t maxMemoryTiles_;
    std::mutex mutex_;
    std::list<LruEntry> lruList_;
    std::unordered_map<MemKey, std::list<LruEntry>::iterator, MemKeyHash> lruMap_;
};

} // namespace xaero_viewer
