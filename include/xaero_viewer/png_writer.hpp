#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>

namespace xaero_viewer {

struct PngWriteResult {
    bool ok = false;
    std::string error;
};

// Writes an RGBA8 buffer (width * height * 4 bytes) to a PNG file losslessly.
PngWriteResult writeRgbaPng(
    const std::filesystem::path& outPath,
    int width,
    int height,
    std::span<const uint8_t> rgbaPixels
);

// Streaming row-by-row RGBA8 PNG writer for large exports with minimal memory usage.
class StreamingPngWriter {
public:
    StreamingPngWriter();
    ~StreamingPngWriter();

    StreamingPngWriter(const StreamingPngWriter&) = delete;
    StreamingPngWriter& operator=(const StreamingPngWriter&) = delete;

    PngWriteResult open(const std::filesystem::path& outPath, int width, int height);
    PngWriteResult writeRow(std::span<const uint8_t> rgbaRow);
    PngWriteResult finish();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Streaming row-by-row RGBA8 PNG reader for memory-safe tile stitching.
class StreamingPngReader {
public:
    StreamingPngReader();
    ~StreamingPngReader();

    StreamingPngReader(const StreamingPngReader&) = delete;
    StreamingPngReader& operator=(const StreamingPngReader&) = delete;

    PngWriteResult open(const std::filesystem::path& inPath, int& outWidth, int& outHeight);
    PngWriteResult readRow(uint8_t* dstRgbaRow);
    void close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace xaero_viewer
