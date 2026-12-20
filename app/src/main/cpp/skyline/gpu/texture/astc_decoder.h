// SPDX-License-Identifier: MPL-2.0
// Copyright © 2022 Skyline Team and Contributors (https://github.com/skyline-emu/)

#pragma once

#include <cstddef>
#include <cstdint>

namespace skyline::gpu::astc {
    /**
     * @brief Decodes a single 2D ASTC LDR image into packed R8G8B8A8 texels
     * @param source The ASTC compressed blocks, 16 bytes per block in row-major order, there must be ceil(width / blockWidth) * ceil(height / blockHeight) blocks
     * @param destination The output buffer, it must be able to hold width * height * 4 bytes
     * @param width The width of the image in texels
     * @param height The height of the image in texels
     * @param blockWidth The ASTC block width in texels, one of 4, 5, 6, 8, 10 or 12
     * @param blockHeight The ASTC block height in texels, one of 4, 5, 6, 8 or 10
     * @note Only the LDR subset of ASTC is supported as this is all the Switch TIC formats use, sRGB conversion is intentionally left to the host image format as with the BCn decoders
     * @note Blocks that extend past the image bounds are decoded in full and clipped on write, matching hardware sampling behaviour for edge blocks
     * @note Texels decoded from NaN endpoints are written as opaque magenta to make corrupted data visible, this mirrors SwiftShader's software decoder
     */
    void DecodeR8G8B8A8(const uint8_t *source, uint8_t *destination, size_t width, size_t height, size_t blockWidth, size_t blockHeight);
}