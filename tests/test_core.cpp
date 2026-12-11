#include "xaero_viewer/coord_math.hpp"
#include "xaero_viewer/map_exporter.hpp"
#include "xaero_viewer/map_scanner.hpp"
#include "xaero_viewer/png_writer.hpp"
#include "xaero_viewer/region_parser.hpp"
#include "xaero_viewer/region_renderer.hpp"
#include "xaero_viewer/tile_cache.hpp"
#include "xaero_viewer/zip_reader.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <vector>

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
            std::exit(1); \
        } \
    } while (0)

using namespace xaero_viewer;

static void testCoordMath() {
    CHECK(floorDiv(0, 512) == 0);
    CHECK(floorDiv(511, 512) == 0);
    CHECK(floorDiv(512, 512) == 1);
    CHECK(floorMod(511, 512) == 511);
    CHECK(floorMod(512, 512) == 0);

    // Negative coordinates must floor toward -infinity, not truncate toward 0
    CHECK(floorDiv(-1, 512) == -1);
    CHECK(floorDiv(-512, 512) == -1);
    CHECK(floorDiv(-513, 512) == -2);
    CHECK(floorMod(-1, 512) == 511);
    CHECK(floorMod(-512, 512) == 0);
    CHECK(floorMod(-513, 512) == 511);

    auto [rx, rz] = worldToRegion(-1, -513);
    CHECK(rx == -1 && rz == -2);
    auto [lx, lz] = worldToRegionLocal(-1, -513);
    CHECK(lx == 511 && lz == 511);

    std::cout << "[PASS] testCoordMath\n";
}

static void testFilenameParsing() {
    int32_t x = 0, z = 0;
    CHECK(parseRegionFilename("0_0.zip", x, z) && x == 0 && z == 0);
    CHECK(parseRegionFilename("-3_12.zip", x, z) && x == -3 && z == 12);
    CHECK(parseRegionFilename("-1_-1.zip", x, z) && x == -1 && z == -1);
    CHECK(!parseRegionFilename("0_0.xwmc", x, z));
    CHECK(!parseRegionFilename("bad_name_1.zip", x, z));
    CHECK(!parseRegionFilename(".lock", x, z));
    std::cout << "[PASS] testFilenameParsing\n";
}

static void testSyntheticFormat68AndPng() {
    // Build a minimal valid Format 6.8 region payload (1 tileChunk at (0,0), chunk 0 populated with grass_block)
    std::vector<uint8_t> buf;
    auto pushU8 = [&](uint8_t v) { buf.push_back(v); };
    auto pushI32BE = [&](int32_t v) {
        uint32_t u = static_cast<uint32_t>(v);
        buf.push_back(static_cast<uint8_t>((u >> 24) & 0xFF));
        buf.push_back(static_cast<uint8_t>((u >> 16) & 0xFF));
        buf.push_back(static_cast<uint8_t>((u >> 8) & 0xFF));
        buf.push_back(static_cast<uint8_t>(u & 0xFF));
    };

    pushU8(0xFF);
    pushI32BE((6 << 16) | 8); // Version 6.8
    pushU8(0x00);             // TileChunk (0, 0)

    // Chunk 0: 256 implicit grass pixels (params = 0x00040F00 -> height 64, light 15, NOT_GRASS=0)
    for (int i = 0; i < 256; ++i) {
        pushI32BE((64 << 12) | (15 << 8));
    }
    pushU8(1);    // interpretationVersion
    pushI32BE(0); // caveStart
    pushU8(0);    // caveDepth

    // Remaining 15 chunks empty (-1)
    for (int t = 1; t < 16; ++t) {
        pushI32BE(-1);
    }

    auto pres = parseRegionBytes(buf, "synthetic.xaero");
    CHECK(pres.ok);
    CHECK(pres.region.majorVersion == 6 && pres.region.minorVersion == 8);
    CHECK(pres.region.tileChunkCount == 1);
    CHECK(pres.region.chunkCount == 1);
    CHECK(pres.region.populatedPixelCount == 256);

    auto rgba = renderRegionToRgba(pres.region);
    CHECK(rgba.size() == 512ULL * 512ULL * 4ULL);
    // Pixel (0, 0) should be opaque grass green; pixel (16, 0) should be transparent
    CHECK(rgba[3] == 255);
    CHECK(rgba[(16) * 4 + 3] == 0);

    // Verify PNG write + streaming read roundtrip
    const std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "xaero_viewer_test";
    std::filesystem::create_directories(tmpDir);
    const std::filesystem::path tmpPng = tmpDir / "synth.png";
    auto wres = writeRgbaPng(tmpPng, 512, 512, rgba);
    CHECK(wres.ok);

    StreamingPngReader reader;
    int rw = 0, rh = 0;
    CHECK(reader.open(tmpPng, rw, rh).ok);
    CHECK(rw == 512 && rh == 512);
    std::vector<uint8_t> row(512 * 4);
    CHECK(reader.readRow(row.data()).ok);
    CHECK(row[0] == rgba[0] && row[1] == rgba[1] && row[2] == rgba[2] && row[3] == rgba[3]);
    reader.close();
    std::filesystem::remove_all(tmpDir);

    // Verify error handling on corrupted input
    uint8_t badData[5] = {0x00, 0x00, 0x00, 0x00, 0x00};
    auto badRes = parseRegionBytes(badData, "corrupt.xaero");
    CHECK(!badRes.ok && !badRes.error.empty());

    std::cout << "[PASS] testSyntheticFormat68AndPng\n";
}

static void testOptionalLocalSample() {
    const std::filesystem::path samplePath = "sample/0_0.zip";
    if (!std::filesystem::exists(samplePath)) {
        std::cout << "[SKIP] testOptionalLocalSample (sample/0_0.zip not present)\n";
        return;
    }

    auto zres = readZipEntry(samplePath, "region.xaero");
    CHECK(zres.ok);
    CHECK(zres.data[0] == 0xFF);

    auto pres = parseRegionBytes(zres.data, "0_0.zip");
    CHECK(pres.ok);
    CHECK(pres.region.majorVersion == 6 && pres.region.minorVersion == 8);
    CHECK(pres.region.populatedPixelCount > 0);
    std::cout << "[PASS] testOptionalLocalSample\n";
}

int main() {
    testCoordMath();
    testFilenameParsing();
    testSyntheticFormat68AndPng();
    testOptionalLocalSample();
    std::cout << "ALL CORE TESTS PASSED!\n";
    return 0;
}
