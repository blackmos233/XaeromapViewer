#include "xaero_viewer/tile_cache.hpp"
#include "xaero_viewer/region_parser.hpp"

#include <cstring>
#include <format>
#include <fstream>

namespace xaero_viewer {

namespace {

constexpr uint32_t kDiskMagic = 0x52564D58U; // "XMVR"
constexpr size_t kTileBytes = static_cast<size_t>(RegionData::kWidth) * RegionData::kHeight * 4;

struct DiskTileHeader {
    uint32_t magic;
    uint32_t version;
    uint64_t sourceSize;
    int64_t sourceMtime;
    uint32_t optionsHash;
    uint32_t reserved;
};

uint32_t hashRenderOptions(const RenderOptions& o) {
    uint32_t h = 0;
    if (o.enableBiomeTint) h |= 1U << 0;
    if (o.enableOverlays) h |= 1U << 1;
    if (o.enableHeightShading) h |= 1U << 2;
    if (o.enableLighting) h |= 1U << 3;
    return h;
}

uint64_t fnv1a64(std::string_view s) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

bool getFileStat(const std::filesystem::path& p, uint64_t& outSize, int64_t& outMtime) {
    std::error_code ec;
    outSize = std::filesystem::file_size(p, ec);
    if (ec) return false;
    auto wt = std::filesystem::last_write_time(p, ec);
    if (ec) return false;
    outMtime = wt.time_since_epoch().count();
    return true;
}

} // namespace

size_t RegionTileCache::MemKeyHash::operator()(const MemKey& k) const noexcept {
    size_t h1 = std::hash<std::string>{}(k.pathKey);
    size_t h2 = std::hash<uint32_t>{}(k.optionsHash);
    return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
}

RegionTileCache::RegionTileCache(std::filesystem::path diskCacheDir, size_t maxMemoryTiles)
    : diskCacheDir_(std::move(diskCacheDir)), maxMemoryTiles_(maxMemoryTiles) {}

void RegionTileCache::setDiskCacheDir(std::filesystem::path dir) {
    std::lock_guard lock(mutex_);
    diskCacheDir_ = std::move(dir);
}

void RegionTileCache::setMaxMemoryTiles(size_t maxTiles) {
    std::lock_guard lock(mutex_);
    maxMemoryTiles_ = maxTiles;
    while (lruList_.size() > maxMemoryTiles_) {
        lruMap_.erase(lruList_.back().key);
        lruList_.pop_back();
    }
}

void RegionTileCache::clearMemory() {
    std::lock_guard lock(mutex_);
    lruList_.clear();
    lruMap_.clear();
}

std::filesystem::path RegionTileCache::diskPathFor(
    const std::filesystem::path& zipPath,
    int32_t regionX,
    int32_t regionZ,
    uint32_t optionsHash
) const {
    uint64_t dirHash = fnv1a64(zipPath.parent_path().string());
    return diskCacheDir_ / std::format("v{}", kCacheFormatVersion) /
           std::format("{:016x}", dirHash) /
           std::format("{}_{}_opt{}.tile", regionX, regionZ, optionsHash);
}

CachedRegionTile RegionTileCache::getOrRenderRegion(
    const std::filesystem::path& zipPath,
    int32_t regionX,
    int32_t regionZ,
    const RenderOptions& options
) {
    const uint32_t optHash = hashRenderOptions(options);
    const MemKey key{zipPath.string(), optHash};

    // 1. Check in-memory LRU
    {
        std::lock_guard lock(mutex_);
        if (auto it = lruMap_.find(key); it != lruMap_.end()) {
            lruList_.splice(lruList_.begin(), lruList_, it->second);
            return {it->second->rgba, {}, true};
        }
    }

    uint64_t srcSize = 0;
    int64_t srcMtime = 0;
    const bool hasStat = getFileStat(zipPath, srcSize, srcMtime);

    // 2. Check disk cache
    std::filesystem::path cacheFile;
    if (!diskCacheDir_.empty() && hasStat) {
        cacheFile = diskPathFor(zipPath, regionX, regionZ, optHash);
        std::ifstream in(cacheFile, std::ios::binary);
        if (in) {
            DiskTileHeader hdr{};
            if (in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr)) &&
                hdr.magic == kDiskMagic &&
                hdr.version == kCacheFormatVersion &&
                hdr.sourceSize == srcSize &&
                hdr.sourceMtime == srcMtime &&
                hdr.optionsHash == optHash) {
                auto buf = std::make_shared<std::vector<uint8_t>>(kTileBytes);
                if (in.read(reinterpret_cast<char*>(buf->data()), static_cast<std::streamsize>(kTileBytes))) {
                    std::lock_guard lock(mutex_);
                    if (maxMemoryTiles_ > 0) {
                        if (auto it = lruMap_.find(key); it == lruMap_.end()) {
                            lruList_.push_front({key, buf});
                            lruMap_[key] = lruList_.begin();
                            while (lruList_.size() > maxMemoryTiles_) {
                                lruMap_.erase(lruList_.back().key);
                                lruList_.pop_back();
                            }
                        }
                    }
                    return {buf, {}, true};
                }
            }
        }
    }

    // 3. Parse & render from ZIP
    auto parseRes = loadRegionFromZip(zipPath);
    if (!parseRes.ok) {
        return {nullptr, parseRes.error, false};
    }
    auto rendered = std::make_shared<std::vector<uint8_t>>(renderRegionToRgba(parseRes.region, options));

    // Write to disk cache (best-effort)
    if (!cacheFile.empty() && hasStat) {
        std::error_code ec;
        std::filesystem::create_directories(cacheFile.parent_path(), ec);
        std::ofstream out(cacheFile, std::ios::binary | std::ios::trunc);
        if (out) {
            DiskTileHeader hdr{kDiskMagic, kCacheFormatVersion, srcSize, srcMtime, optHash, 0};
            out.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
            out.write(reinterpret_cast<const char*>(rendered->data()), static_cast<std::streamsize>(kTileBytes));
        }
    }

    // Store in memory LRU
    {
        std::lock_guard lock(mutex_);
        if (maxMemoryTiles_ > 0) {
            if (auto it = lruMap_.find(key); it == lruMap_.end()) {
                lruList_.push_front({key, rendered});
                lruMap_[key] = lruList_.begin();
                while (lruList_.size() > maxMemoryTiles_) {
                    lruMap_.erase(lruList_.back().key);
                    lruList_.pop_back();
                }
            }
        }
    }

    return {rendered, {}, true};
}

} // namespace xaero_viewer
