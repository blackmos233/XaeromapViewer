#include "xaero_viewer/png_writer.hpp"

#include <png.h>

#include <cstdio>
#include <format>

namespace xaero_viewer {

namespace {

FILE* openBinaryWrite(const std::filesystem::path& p) {
#ifdef _WIN32
    return _wfopen(p.wstring().c_str(), L"wb");
#else
    return std::fopen(p.string().c_str(), "wb");
#endif
}

FILE* openBinaryRead(const std::filesystem::path& p) {
#ifdef _WIN32
    return _wfopen(p.wstring().c_str(), L"rb");
#else
    return std::fopen(p.string().c_str(), "rb");
#endif
}

} // namespace

struct StreamingPngWriter::Impl {
    FILE* fp = nullptr;
    png_structp png = nullptr;
    png_infop info = nullptr;
    int width = 0;
    int height = 0;
    int rowsWritten = 0;
    bool finished = false;
    std::filesystem::path path;

    void cleanup() {
        if (png || info) {
            png_destroy_write_struct(png ? &png : nullptr, info ? &info : nullptr);
        }
        if (fp) {
            std::fclose(fp);
            fp = nullptr;
        }
    }

    ~Impl() {
        cleanup();
    }
};

StreamingPngWriter::StreamingPngWriter() = default;
StreamingPngWriter::~StreamingPngWriter() = default;

PngWriteResult StreamingPngWriter::open(const std::filesystem::path& outPath, int width, int height) {
    PngWriteResult res;
    if (width <= 0 || height <= 0) {
        res.error = std::format("invalid PNG dimensions {}x{}", width, height);
        return res;
    }

    std::error_code ec;
    if (outPath.has_parent_path()) {
        std::filesystem::create_directories(outPath.parent_path(), ec);
    }

    impl_ = std::make_unique<Impl>();
    impl_->path = outPath;
    impl_->width = width;
    impl_->height = height;

    impl_->fp = openBinaryWrite(outPath);
    if (!impl_->fp) {
        res.error = std::format("failed to open output PNG for writing: {}", outPath.string());
        impl_.reset();
        return res;
    }

    impl_->png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!impl_->png) {
        res.error = "png_create_write_struct failed";
        impl_.reset();
        return res;
    }

    impl_->info = png_create_info_struct(impl_->png);
    if (!impl_->info) {
        res.error = "png_create_info_struct failed";
        impl_.reset();
        return res;
    }

    if (setjmp(png_jmpbuf(impl_->png))) {
        res.error = std::format("libpng write error in {}", outPath.string());
        impl_.reset();
        return res;
    }

    png_init_io(impl_->png, impl_->fp);
    png_set_IHDR(
        impl_->png,
        impl_->info,
        static_cast<png_uint_32>(width),
        static_cast<png_uint_32>(height),
        8,
        PNG_COLOR_TYPE_RGBA,
        PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_DEFAULT,
        PNG_FILTER_TYPE_DEFAULT
    );
    // Fast lossless compression level (6 is default, 3 is much faster for huge maps)
    png_set_compression_level(impl_->png, 4);
    png_write_info(impl_->png, impl_->info);

    res.ok = true;
    return res;
}

PngWriteResult StreamingPngWriter::writeRow(std::span<const uint8_t> rgbaRow) {
    PngWriteResult res;
    if (!impl_ || impl_->finished) {
        res.error = "StreamingPngWriter is not open";
        return res;
    }
    const size_t expectedBytes = static_cast<size_t>(impl_->width) * 4;
    if (rgbaRow.size() < expectedBytes) {
        res.error = std::format("row buffer too small: {} < {}", rgbaRow.size(), expectedBytes);
        return res;
    }
    if (impl_->rowsWritten >= impl_->height) {
        res.error = "wrote more rows than PNG height";
        return res;
    }

    if (setjmp(png_jmpbuf(impl_->png))) {
        res.error = std::format("libpng row write error in {}", impl_->path.string());
        return res;
    }

    png_const_bytep rowPtr = rgbaRow.data();
    png_write_row(impl_->png, rowPtr);
    impl_->rowsWritten++;
    res.ok = true;
    return res;
}

PngWriteResult StreamingPngWriter::finish() {
    PngWriteResult res;
    if (!impl_) {
        res.error = "StreamingPngWriter not initialized";
        return res;
    }
    if (impl_->finished) {
        res.ok = true;
        return res;
    }
    if (impl_->rowsWritten != impl_->height) {
        res.error = std::format("PNG incomplete: wrote {} of {} rows", impl_->rowsWritten, impl_->height);
        return res;
    }

    if (setjmp(png_jmpbuf(impl_->png))) {
        res.error = std::format("libpng finish error in {}", impl_->path.string());
        return res;
    }

    png_write_end(impl_->png, impl_->info);
    impl_->finished = true;
    impl_->cleanup();
    res.ok = true;
    return res;
}

PngWriteResult writeRgbaPng(
    const std::filesystem::path& outPath,
    int width,
    int height,
    std::span<const uint8_t> rgbaPixels
) {
    const size_t needed = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    if (rgbaPixels.size() < needed) {
        return {false, std::format("RGBA buffer too small: {} < {}", rgbaPixels.size(), needed)};
    }
    StreamingPngWriter writer;
    auto res = writer.open(outPath, width, height);
    if (!res.ok) return res;

    const size_t rowStride = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y) {
        res = writer.writeRow(rgbaPixels.subspan(static_cast<size_t>(y) * rowStride, rowStride));
        if (!res.ok) return res;
    }
    return writer.finish();
}

struct StreamingPngReader::Impl {
    FILE* fp = nullptr;
    png_structp png = nullptr;
    png_infop info = nullptr;
    int width = 0;
    int height = 0;
    int rowsRead = 0;
    std::filesystem::path path;

    void cleanup() {
        if (png || info) {
            png_destroy_read_struct(png ? &png : nullptr, info ? &info : nullptr, nullptr);
        }
        if (fp) {
            std::fclose(fp);
            fp = nullptr;
        }
    }

    ~Impl() {
        cleanup();
    }
};

StreamingPngReader::StreamingPngReader() = default;
StreamingPngReader::~StreamingPngReader() = default;

void StreamingPngReader::close() {
    impl_.reset();
}

PngWriteResult StreamingPngReader::open(const std::filesystem::path& inPath, int& outWidth, int& outHeight) {
    PngWriteResult res;
    impl_ = std::make_unique<Impl>();
    impl_->path = inPath;
    impl_->fp = openBinaryRead(inPath);
    if (!impl_->fp) {
        res.error = std::format("failed to open PNG for reading: {}", inPath.string());
        impl_.reset();
        return res;
    }

    uint8_t sig[8]{};
    if (std::fread(sig, 1, 8, impl_->fp) != 8 || png_sig_cmp(sig, 0, 8) != 0) {
        res.error = std::format("invalid PNG signature in {}", inPath.string());
        impl_.reset();
        return res;
    }

    impl_->png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!impl_->png) {
        res.error = "png_create_read_struct failed";
        impl_.reset();
        return res;
    }

    impl_->info = png_create_info_struct(impl_->png);
    if (!impl_->info) {
        res.error = "png_create_info_struct failed";
        impl_.reset();
        return res;
    }

    if (setjmp(png_jmpbuf(impl_->png))) {
        res.error = std::format("libpng read error in {}", inPath.string());
        impl_.reset();
        return res;
    }

    png_init_io(impl_->png, impl_->fp);
    png_set_sig_bytes(impl_->png, 8);
    png_read_info(impl_->png, impl_->info);

    png_uint_32 w = 0, h = 0;
    int bitDepth = 0, colorType = 0;
    png_get_IHDR(impl_->png, impl_->info, &w, &h, &bitDepth, &colorType, nullptr, nullptr, nullptr);

    if (bitDepth == 16) png_set_strip_16(impl_->png);
    if (colorType == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(impl_->png);
    if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8) png_set_expand_gray_1_2_4_to_8(impl_->png);
    if (png_get_valid(impl_->png, impl_->info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(impl_->png);
    if (colorType == PNG_COLOR_TYPE_RGB || colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(impl_->png, 0xFF, PNG_FILLER_AFTER);
    }
    if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(impl_->png);
    }

    png_read_update_info(impl_->png, impl_->info);
    impl_->width = static_cast<int>(w);
    impl_->height = static_cast<int>(h);
    outWidth = impl_->width;
    outHeight = impl_->height;
    res.ok = true;
    return res;
}

PngWriteResult StreamingPngReader::readRow(uint8_t* dstRgbaRow) {
    PngWriteResult res;
    if (!impl_ || !impl_->png) {
        res.error = "StreamingPngReader is not open";
        return res;
    }
    if (impl_->rowsRead >= impl_->height) {
        res.error = "read past end of PNG";
        return res;
    }
    if (setjmp(png_jmpbuf(impl_->png))) {
        res.error = std::format("libpng readRow error in {}", impl_->path.string());
        return res;
    }
    png_read_row(impl_->png, dstRgbaRow, nullptr);
    impl_->rowsRead++;
    res.ok = true;
    return res;
}

} // namespace xaero_viewer
