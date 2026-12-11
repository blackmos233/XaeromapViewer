#include "xaero_viewer/zip_reader.hpp"

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <limits>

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

bool inflateRaw(
    const uint8_t* src,
    size_t srcSize,
    size_t expectedSize,
    size_t maxUncompressedBytes,
    std::vector<uint8_t>& out,
    std::string& err
) {
    if (expectedSize > maxUncompressedBytes) {
        err = std::format("uncompressed size {} exceeds safety limit {}", expectedSize, maxUncompressedBytes);
        return false;
    }

    z_stream strm{};
    if (inflateInit2(&strm, -MAX_WBITS) != Z_OK) {
        err = "inflateInit2 failed";
        return false;
    }

    struct ZStreamGuard {
        z_stream* s;
        ~ZStreamGuard() { inflateEnd(s); }
    } guard{&strm};

    out.clear();
    out.reserve(std::min(expectedSize, maxUncompressedBytes));

    strm.next_in = const_cast<Bytef*>(src);
    strm.avail_in = static_cast<uInt>(srcSize);

    uint8_t buf[65536];
    int ret = Z_OK;
    do {
        strm.next_out = buf;
        strm.avail_out = sizeof(buf);
        ret = inflate(&strm, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            err = std::format("zlib inflate error ({}): {}", ret, strm.msg ? strm.msg : "unknown");
            return false;
        }
        size_t have = sizeof(buf) - strm.avail_out;
        if (out.size() + have > maxUncompressedBytes) {
            err = std::format("decompressed stream exceeded safety limit {}", maxUncompressedBytes);
            return false;
        }
        out.insert(out.end(), buf, buf + have);
    } while (ret != Z_STREAM_END);

    return true;
}

} // namespace

ZipReadResult readZipEntry(
    const std::filesystem::path& zipPath,
    const std::string& targetEntry,
    size_t maxUncompressedBytes
) {
    ZipReadResult res;
    std::ifstream file(zipPath, std::ios::binary | std::ios::ate);
    if (!file) {
        res.error = std::format("failed to open ZIP file: {}", zipPath.string());
        return res;
    }

    const std::streamoff fileSizeOff = file.tellg();
    if (fileSizeOff < 22 || fileSizeOff > static_cast<std::streamoff>(256ULL * 1024ULL * 1024ULL)) {
        res.error = std::format("invalid ZIP file size ({}) in {}", fileSizeOff, zipPath.string());
        return res;
    }

    const size_t fileSize = static_cast<size_t>(fileSizeOff);
    std::vector<uint8_t> raw(fileSize);
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(raw.data()), fileSizeOff)) {
        res.error = std::format("failed to read ZIP file: {}", zipPath.string());
        return res;
    }

    // Locate End of Central Directory (EOCD) signature 0x06054b50
    size_t eocdPos = std::string::npos;
    const size_t minSearch = (fileSize > 65557) ? (fileSize - 65557) : 0;
    for (size_t i = fileSize - 22; ; --i) {
        if (raw[i] == 0x50 && raw[i + 1] == 0x4B && raw[i + 2] == 0x05 && raw[i + 3] == 0x06) {
            uint16_t commentLen = readU16LE(&raw[i + 20]);
            if (i + 22 + commentLen == fileSize) {
                eocdPos = i;
                break;
            }
        }
        if (i == minSearch) break;
    }

    if (eocdPos == std::string::npos) {
        res.error = std::format("EOCD signature not found in {}", zipPath.string());
        return res;
    }

    const uint16_t entryCount = readU16LE(&raw[eocdPos + 10]);
    const uint32_t cdSize = readU32LE(&raw[eocdPos + 12]);
    const uint32_t cdOffset = readU32LE(&raw[eocdPos + 16]);

    if (static_cast<uint64_t>(cdOffset) + cdSize > eocdPos) {
        res.error = std::format("corrupt central directory bounds in {}", zipPath.string());
        return res;
    }

    struct CdEntry {
        std::string name;
        uint16_t method = 0;
        uint32_t compSize = 0;
        uint32_t uncompSize = 0;
        uint32_t localHeaderOffset = 0;
    };

    CdEntry chosen{};
    bool found = false;
    size_t pos = cdOffset;
    for (uint16_t idx = 0; idx < entryCount; ++idx) {
        if (pos + 46 > fileSize) {
            res.error = std::format("truncated central directory entry in {}", zipPath.string());
            return res;
        }
        if (readU32LE(&raw[pos]) != 0x02014B50U) {
            res.error = std::format("invalid central directory signature in {}", zipPath.string());
            return res;
        }
        uint16_t method = readU16LE(&raw[pos + 10]);
        uint32_t compSize = readU32LE(&raw[pos + 20]);
        uint32_t uncompSize = readU32LE(&raw[pos + 24]);
        uint16_t nameLen = readU16LE(&raw[pos + 28]);
        uint16_t extraLen = readU16LE(&raw[pos + 30]);
        uint16_t commentLen = readU16LE(&raw[pos + 32]);
        uint32_t localOff = readU32LE(&raw[pos + 42]);

        if (pos + 46 + nameLen + extraLen + commentLen > fileSize) {
            res.error = std::format("central directory entry overflows file in {}", zipPath.string());
            return res;
        }

        std::string name(reinterpret_cast<const char*>(&raw[pos + 46]), nameLen);
        pos += 46 + nameLen + extraLen + commentLen;

        if (name == targetEntry) {
            chosen = {name, method, compSize, uncompSize, localOff};
            found = true;
            break;
        }
        if (!found && !name.empty() && name.back() != '/') {
            chosen = {name, method, compSize, uncompSize, localOff};
            found = true;
        }
    }

    if (!found) {
        res.error = std::format("no valid file entry found in {}", zipPath.string());
        return res;
    }

    if (static_cast<uint64_t>(chosen.localHeaderOffset) + 30 > fileSize) {
        res.error = std::format("local header offset out of bounds in {}", zipPath.string());
        return res;
    }

    const size_t lh = chosen.localHeaderOffset;
    if (readU32LE(&raw[lh]) != 0x04034B50U) {
        res.error = std::format("invalid local file header signature in {}", zipPath.string());
        return res;
    }

    const uint16_t lhNameLen = readU16LE(&raw[lh + 26]);
    const uint16_t lhExtraLen = readU16LE(&raw[lh + 28]);
    const uint64_t dataOffset = static_cast<uint64_t>(lh) + 30 + lhNameLen + lhExtraLen;

    if (dataOffset + chosen.compSize > fileSize) {
        res.error = std::format("compressed payload out of bounds in {}", zipPath.string());
        return res;
    }

    if (chosen.uncompSize > maxUncompressedBytes) {
        res.error = std::format("entry '{}' uncompressed size {} exceeds limit {} in {}",
                                chosen.name, chosen.uncompSize, maxUncompressedBytes, zipPath.string());
        return res;
    }

    res.entryName = chosen.name;
    if (chosen.method == 0) {
        if (chosen.compSize != chosen.uncompSize) {
            res.error = std::format("stored entry size mismatch in {}", zipPath.string());
            return res;
        }
        res.data.assign(raw.begin() + dataOffset, raw.begin() + dataOffset + chosen.compSize);
        res.ok = true;
        return res;
    } else if (chosen.method == 8) {
        std::string infErr;
        if (!inflateRaw(&raw[dataOffset], chosen.compSize, chosen.uncompSize, maxUncompressedBytes, res.data, infErr)) {
            res.error = std::format("inflate failed for '{}' in {}: {}", chosen.name, zipPath.string(), infErr);
            return res;
        }
        res.ok = true;
        return res;
    } else {
        res.error = std::format("unsupported compression method {} in {}", chosen.method, zipPath.string());
        return res;
    }
}

} // namespace xaero_viewer
