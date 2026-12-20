// SPDX-License-Identifier: MPL-2.0
// Copyright © 2022 Skyline Team and Contributors (https://github.com/skyline-emu/)

// The decoding core is the ARM astc-encoder reference decoder, vendored unmodified from SwiftShader's
// third_party/astc-encoder roll (Apache-2.0), see astc/README.md for provenance. This wrapper provides
// the Strato specific block iteration, edge clipping and output formatting, mirroring the behaviour of
// SwiftShader's own ASTC_Decoder which uses the same core.

#include <common.h>
#include "astc_decoder.h"
#include "astc/astc_codec_internals.h"

#include <array>
#include <cstring>
#include <mutex>

namespace skyline::gpu::astc {
    namespace {
        /**
         * @brief The ASTC block sizes that can appear in a Switch TIC, indexed by BlockSizeId
         */
        constexpr std::array<std::pair<u32, u32>, 14> BlockSizes{{
            {4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6}, {8, 8}, {10, 5}, {10, 6}, {10, 8}, {10, 10}, {12, 10}, {12, 12},
        }};

        struct DecoderState {
            std::mutex mutex; //!< Protects the descriptor cache and the quantization mode table
            std::array<std::unique_ptr<block_size_descriptor>, BlockSizes.size()> descriptors{}; //!< A lazily initialized descriptor per block size, these are around 1 MiB each and expensive to construct so they are cached for the lifetime of the process
            bool quantizationModeTableBuilt{}; //!< If build_quantization_mode_table() has been called
        };

        DecoderState &GetDecoderState() {
            static DecoderState state;
            return state;
        }

        /**
         * @return The index of the supplied block size within BlockSizes or -1 if it isn't a valid ASTC block size
         */
        i32 FindBlockSizeId(u32 blockWidth, u32 blockHeight) {
            for (size_t i{}; i < BlockSizes.size(); i++)
                if (BlockSizes[i].first == blockWidth && BlockSizes[i].second == blockHeight)
                    return static_cast<i32>(i);

            return -1;
        }

        /**
         * @brief Gets the cached block size descriptor for the supplied block size, initializing it on first use
         * @note The returned descriptor is only mutated during initialization, all decoding is read only and can happen concurrently afterwards
         */
        const block_size_descriptor *GetDescriptor(u32 blockWidth, u32 blockHeight) {
            auto &state{GetDecoderState()};
            std::scoped_lock lock{state.mutex};

            if (!state.quantizationModeTableBuilt) {
                build_quantization_mode_table();
                state.quantizationModeTableBuilt = true;
            }

            auto id{FindBlockSizeId(blockWidth, blockHeight)};
            if (id < 0) [[unlikely]]
                throw exception("Unsupported ASTC block size: {}x{}", blockWidth, blockHeight);

            if (!state.descriptors[id]) {
                state.descriptors[id] = std::make_unique<block_size_descriptor>();
                init_block_size_descriptor(static_cast<int>(blockWidth), static_cast<int>(blockHeight), 1, state.descriptors[id].get());
            }

            return state.descriptors[id].get();
        }

        /**
         * @brief Clamps a decoded linear color component to [0, 1] and converts it to an 8-bit value
         */
        constexpr u8 ClampToByte(float value) {
            value = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
            return static_cast<u8>(value * 255.0f + 0.5f);
        }
    }

    void DecodeR8G8B8A8(const uint8_t *source, uint8_t *destination, size_t width, size_t height, size_t blockWidth, size_t blockHeight) {
        if (!source || !destination) [[unlikely]]
            throw exception("ASTC decode called with null buffers");
        if (!width || !height) [[unlikely]]
            throw exception("ASTC decode called with empty dimensions");

        auto *bsd{GetDescriptor(blockWidth, blockHeight)};

        const auto blocksX{util::DivideCeil<size_t>(width, blockWidth)};
        const auto blocksY{util::DivideCeil<size_t>(height, blockHeight)};

        // These are large but only live for the duration of a single image decode
        imageblock block{};
        symbolic_compressed_block symbolic{};

        const auto *compressed{source};
        for (size_t blockY{}; blockY < blocksY; blockY++) {
            for (size_t blockX{}; blockX < blocksX; blockX++, compressed += 16) {
                physical_compressed_block physical;
                std::memcpy(physical.data, compressed, sizeof(physical.data));

                physical_to_symbolic(bsd, physical, &symbolic);
                decompress_symbolic_block(DECODE_LDR, bsd, static_cast<int>(blockX * blockWidth), static_cast<int>(blockY * blockHeight), 0, &symbolic, &block);

                const auto *texels{block.orig_data};
                const auto *nanTexels{block.nan_texel};
                for (size_t y{}; y < blockHeight; y++) {
                    const auto destY{blockY * blockHeight + y};
                    if (destY >= height) [[unlikely]]
                        break;

                    for (size_t x{}; x < blockWidth; x++, texels += 4, nanTexels++) {
                        const auto destX{blockX * blockWidth + x};
                        if (destX >= width) [[unlikely]]
                            break;

                        auto *pixel{destination + (destY * width + destX) * 4};
                        if (*nanTexels) { // A NaN texel cannot be represented, write opaque magenta to make the corruption visible as SwiftShader does
                            pixel[0] = 0xFF;
                            pixel[1] = 0x00;
                            pixel[2] = 0xFF;
                            pixel[3] = 0xFF;
                        } else {
                            pixel[0] = ClampToByte(texels[0]);
                            pixel[1] = ClampToByte(texels[1]);
                            pixel[2] = ClampToByte(texels[2]);
                            pixel[3] = ClampToByte(texels[3]);
                        }
                    }
                }
            }
        }
    }
}