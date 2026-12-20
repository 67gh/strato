// SPDX-License-Identifier: MPL-2.0
// Standalone functional tests for the Strato ASTC decoder wrapper, see run.sh for the build
#include <common.h>

#include "gpu/texture/astc_decoder.h"

#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

static int failures{};

#define CHECK(condition, ...) do { if (!(condition)) { printf("FAIL: "); printf(__VA_ARGS__); printf(" (line %d)\n", __LINE__); failures++; } } while (0)

using namespace skyline::gpu::astc;

static void TestZeroBlockDecodesMagenta() {
    // Block mode 0 fails decode_block_mode_2d so permit_decode is 0, the block is an
    // error block, decompress marks every texel as NaN and the wrapper writes magenta
    std::vector<uint8_t> source(16, 0);
    std::vector<uint8_t> destination(4 * 4 * 4, 0xAB);
    DecodeR8G8B8A8(source.data(), destination.data(), 4, 4, 4, 4);

    for (size_t i{}; i < 16; i++) {
        CHECK(destination[i * 4 + 0] == 0xFF, "zero block texel %zu R = %d", i, destination[i * 4 + 0]);
        CHECK(destination[i * 4 + 1] == 0x00, "zero block texel %zu G = %d", i, destination[i * 4 + 1]);
        CHECK(destination[i * 4 + 2] == 0xFF, "zero block texel %zu B = %d", i, destination[i * 4 + 2]);
        CHECK(destination[i * 4 + 3] == 0xFF, "zero block texel %zu A = %d", i, destination[i * 4 + 3]);
    }
}

static void TestValidBlockDecodesBlack() {
    // Block mode 0x13 is the smallest fully valid mode: 4x2 weight grid with QUANT_8
    // weights (exactly 24 bits, the per-block minimum), no dual plane. Single partition
    // with format word 0 (FMT_LUMINANCE), all zero endpoint and weight data decodes to
    // L=0 with alpha 1 -> opaque black
    uint8_t source[16]{};
    source[0] = 0x13;
    std::vector<uint8_t> destination(4 * 4 * 4, 0xAB);
    DecodeR8G8B8A8(source, destination.data(), 4, 4, 4, 4);

    for (size_t i{}; i < 16; i++) {
        CHECK(destination[i * 4 + 0] == 0, "valid block texel %zu R = %d", i, destination[i * 4 + 0]);
        CHECK(destination[i * 4 + 1] == 0, "valid block texel %zu G = %d", i, destination[i * 4 + 1]);
        CHECK(destination[i * 4 + 2] == 0, "valid block texel %zu B = %d", i, destination[i * 4 + 2]);
        CHECK(destination[i * 4 + 3] == 255, "valid block texel %zu A = %d", i, destination[i * 4 + 3]);
    }
}

static void TestVoidExtentErrorBlockDecodesMagenta() {
    // Block mode bits 2-8 set marks a void-extent block, the reserved bits at 10-11
    // are zero instead of 3 so it is flagged as an error block and decodes to magenta
    uint8_t source[16]{};
    source[0] = 0xFC; // Bits 2-7 set
    source[1] = 0x01; // Bit 8 set, bits 9-10 clear
    std::vector<uint8_t> destination(4 * 4 * 4, 0);
    DecodeR8G8B8A8(source, destination.data(), 4, 4, 4, 4);

    for (size_t i{}; i < 16; i++) {
        CHECK(destination[i * 4 + 0] == 0xFF, "error block texel %zu R = %d", i, destination[i * 4 + 0]);
        CHECK(destination[i * 4 + 1] == 0x00, "error block texel %zu G = %d", i, destination[i * 4 + 1]);
        CHECK(destination[i * 4 + 2] == 0xFF, "error block texel %zu B = %d", i, destination[i * 4 + 2]);
        CHECK(destination[i * 4 + 3] == 0xFF, "error block texel %zu A = %d", i, destination[i * 4 + 3]);
    }
}

static void TestAllBlockSizesAndEdgeClipping() {
    constexpr std::pair<u32, u32> sizes[]{{4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6}, {8, 8}, {10, 5}, {10, 6}, {10, 8}, {10, 10}, {12, 10}, {12, 12}};
    for (auto [blockWidth, blockHeight] : sizes) {
        // Deliberately unaligned dimensions so every edge block is partially clipped
        auto width{blockWidth + 2};
        auto height{blockHeight + 3};
        auto blocksX{(width + blockWidth - 1) / blockWidth};
        auto blocksY{(height + blockHeight - 1) / blockHeight};

        std::vector<uint8_t> source(blocksX * blocksY * 16, 0);
        for (size_t b{}; b < blocksX * blocksY; b++)
            source[b * 16] = 0x13; // Smallest valid block mode for every block, the rest stays zero

        std::vector<uint8_t> first(width * height * 4, 0xCD);
        std::vector<uint8_t> second(width * height * 4, 0xCD);

        DecodeR8G8B8A8(source.data(), first.data(), width, height, blockWidth, blockHeight);
        DecodeR8G8B8A8(source.data(), second.data(), width, height, blockWidth, blockHeight);
        CHECK(first == second, "%ux%u decode is not deterministic", blockWidth, blockHeight);

        // Every texel including the clipped edges must be opaque black
        for (size_t i{}; i < width * height; i++) {
            if (first[i * 4 + 0] != 0 || first[i * 4 + 1] != 0 || first[i * 4 + 2] != 0 || first[i * 4 + 3] != 255) {
                CHECK(false, "%ux%u texel %zu = (%d, %d, %d, %d)", blockWidth, blockHeight, i, first[i * 4 + 0], first[i * 4 + 1], first[i * 4 + 2], first[i * 4 + 3]);
                break;
            }
        }
    }
}

static void TestInvalidArgumentsThrow() {
    std::vector<uint8_t> buffer(64, 0);
    bool threw{};
    try {
        DecodeR8G8B8A8(buffer.data(), buffer.data(), 4, 4, 3, 3); // Not an ASTC block size
    } catch (const skyline::exception &) {
        threw = true;
    }
    CHECK(threw, "invalid block size did not throw");

    threw = false;
    try {
        DecodeR8G8B8A8(buffer.data(), buffer.data(), 0, 4, 4, 4);
    } catch (const skyline::exception &) {
        threw = true;
    }
    CHECK(threw, "zero width did not throw");

    threw = false;
    try {
        DecodeR8G8B8A8(nullptr, buffer.data(), 4, 4, 4, 4);
    } catch (const skyline::exception &) {
        threw = true;
    }
    CHECK(threw, "null source did not throw");
}

static void TestConcurrentDecoding() {
    constexpr std::pair<u32, u32> sizes[]{{4, 4}, {6, 6}, {8, 8}, {10, 10}, {12, 12}, {5, 5}, {8, 6}, {10, 8}};
    std::vector<std::thread> threads;
    for (int t{}; t < 8; t++) {
        threads.emplace_back([t, &sizes]() {
            auto [blockWidth, blockHeight]{sizes[t % 8]};
            std::vector<uint8_t> source(16 * 4, 0);
            for (size_t b{}; b < 4; b++)
                source[b * 16] = 0x13;
            std::vector<uint8_t> destination(8 * 8 * 4, 0);
            for (int i{}; i < 200; i++)
                DecodeR8G8B8A8(source.data(), destination.data(), 8, 8, blockWidth, blockHeight);
        });
    }
    for (auto &thread : threads)
        thread.join();
    CHECK(true, "concurrent decoding completed");
}

int main() {
    TestZeroBlockDecodesMagenta();
    TestValidBlockDecodesBlack();
    TestVoidExtentErrorBlockDecodesMagenta();
    TestAllBlockSizesAndEdgeClipping();
    TestInvalidArgumentsThrow();
    TestConcurrentDecoding();

    if (failures) {
        printf("\n%d CHECK(s) FAILED\n", failures);
        return 1;
    }
    printf("All ASTC decoder tests passed\n");
    return 0;
}
