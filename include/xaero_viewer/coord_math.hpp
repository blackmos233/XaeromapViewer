#pragma once

#include <cstdint>
#include <utility>

namespace xaero_viewer {

// Mathematical floor division (rounds toward -infinity, unlike C++ operator/ which truncates toward 0).
constexpr int64_t floorDiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    int64_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) {
        --q;
    }
    return q;
}

// Mathematical floor modulo in [0, b - 1] for b > 0.
constexpr int64_t floorMod(int64_t a, int64_t b) {
    int64_t r = a % b;
    if (r < 0) {
        r += b;
    }
    return r;
}

constexpr std::pair<int32_t, int32_t> worldToRegion(int32_t blockX, int32_t blockZ) {
    return {
        static_cast<int32_t>(floorDiv(blockX, 512)),
        static_cast<int32_t>(floorDiv(blockZ, 512))
    };
}

constexpr std::pair<int32_t, int32_t> worldToRegionLocal(int32_t blockX, int32_t blockZ) {
    return {
        static_cast<int32_t>(floorMod(blockX, 512)),
        static_cast<int32_t>(floorMod(blockZ, 512))
    };
}

} // namespace xaero_viewer
