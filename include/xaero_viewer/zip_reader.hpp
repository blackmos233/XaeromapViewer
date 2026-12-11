#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace xaero_viewer {

struct ZipReadResult {
    bool ok = false;
    std::vector<uint8_t> data;
    std::string entryName;
    std::string error;
};

// Reads `targetEntry` (or the first entry if not found) from a ZIP archive.
// Enforces maxUncompressedBytes to guard against ZIP bombs and integer overflows.
ZipReadResult readZipEntry(
    const std::filesystem::path& zipPath,
    const std::string& targetEntry = "region.xaero",
    size_t maxUncompressedBytes = 128ULL * 1024ULL * 1024ULL
);

} // namespace xaero_viewer
