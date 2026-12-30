// SPDX-License-Identifier: MPL-2.0
// Copyright © 2021 Skyline Team and Contributors (https://github.com/skyline-emu/)

#pragma once

#include <array>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <vulkan/vulkan.hpp>
#include <shader_compiler/object_pool.h>
#include <shader_compiler/frontend/maxwell/control_flow.h>
#include <shader_compiler/frontend/ir/value.h>
#include <shader_compiler/frontend/ir/basic_block.h>
#include <shader_compiler/frontend/ir/program.h>
#include <shader_compiler/host_translate_info.h>
#include <shader_compiler/profile.h>
#include <shader_compiler/runtime_info.h>
#include <shader_compiler/backend/bindings.h>
#include <common.h>

namespace skyline::gpu {
    /**
     * @brief A value read through the translation environment while compiling a shader stage
     * @note The translated program and emitted SPIR-V depend on these values, so they form part of a cached stage's validity
     */
    struct ShaderCacheDependency {
        enum class Type : u8 {
            ConstantBufferValue,
            TextureType,
            TexelBufferNumericType,
        };

        Type type;
        u32 index;
        u32 offset;
        u32 value;

        bool operator==(const ShaderCacheDependency &) const = default;
    };

    /**
     * @brief Key describing a single compiled graphics pipeline stage
     * @note Includes the incoming descriptor binding counters since SPIR-V binding numbers are assigned cumulatively across stages
     */
    struct GraphicsStageCacheKey {
        enum class ProgramKind : u8 {
            GraphicsShader,
            CombinedVertex,
            GeometryPassthrough,
        };

        ProgramKind kind{};
        std::array<u32, 8> postVtgShaderAttributeSkipMask{};
        u32 textureConstantBufferIndex{};
        bool viewportTransformEnabled{};
        Shader::Backend::Bindings bindings{};

        Shader::Stage stage{};
        u64 hash{};
        u32 baseOffset{};
        u64 binaryHash{};
        u32 binarySize{};

        Shader::Stage secondStage{};
        u64 secondHash{};
        u32 secondBaseOffset{};
        u64 secondBinaryHash{};
        u32 secondBinarySize{};

        Shader::VaryingState geometrySourceStores{};
        Shader::IR::Attribute geometrySourceEmulatedLayer{};
        Shader::OutputTopology geometryOutputTopology{};

        Shader::RuntimeInfo runtimeInfo{};

        bool operator==(const GraphicsStageCacheKey &other) const;
    };

    struct GraphicsStageCacheKeyHash {
        size_t operator()(const GraphicsStageCacheKey &key) const noexcept;
    };

    /**
     * @brief A compiled graphics pipeline stage and the metadata required to build downstream stages
     */
    struct CachedGraphicsStage {
        vk::ShaderModule module{};
        Shader::Info info;
        bool isGeometryPassthrough{};
        Shader::OutputTopology outputTopology{};
        bool rawRequiresLayerEmulation{};
        Shader::IR::Attribute rawEmulatedLayer{};
        Shader::VaryingState rawStores{};
        std::vector<ShaderCacheDependency> dependencies;
        Shader::Backend::Bindings outgoingBindings{};
    };

    /**
     * @brief The Shader Manager is responsible for caching and looking up shaders alongside handling compilation of shaders when not found in any cache
     */
    class ShaderManager {
      public:
        using ConstantBufferRead = std::function<u32(u32 index, u32 offset)>; //!< A function which reads a constant buffer at the specified offset and returns the value
        using GetTextureType = std::function<Shader::TextureType(u32 handle)>; //!< A function which determines the type of a texture from its handle by checking the corresponding TIC
        using GetTexelBufferNumericType = std::function<Shader::ImageNumericType(u32 handle)>; //!< A function which determines the numeric interpretation of a texel buffer TIC entry

        struct ProgramHeaderInfo {
            Shader::OutputTopology outputTopology{};
            bool geometryPassthrough{};
        };

        /**
         * @brief Records the environment reads performed while translating a shader into a dependency list
         */
        class DependencyRecorder {
          private:
            const ConstantBufferRead &constantBufferRead;
            const GetTextureType &getTextureType;
            const GetTexelBufferNumericType &getTexelBufferNumericType;
            std::unordered_map<u64, u32> constantBufferValues;
            std::unordered_map<u32, Shader::TextureType> textureTypes;
            std::unordered_map<u32, Shader::ImageNumericType> texelBufferNumericTypes;
            std::vector<ShaderCacheDependency> dependencies;

          public:
            DependencyRecorder(const ConstantBufferRead &constantBufferRead, const GetTextureType &getTextureType,
                               const GetTexelBufferNumericType &getTexelBufferNumericType);

            u32 ReadConstantBuffer(u32 index, u32 offset);

            Shader::TextureType ReadTextureType(u32 index);

            Shader::ImageNumericType ReadTexelBufferNumericType(u32 index);

            std::vector<ShaderCacheDependency> TakeDependencies();
        };

      private:
        GPU &gpu;
        Shader::HostTranslateInfo hostTranslateInfo;
        Shader::Profile profile;
        Shader::ObjectPool<Shader::Maxwell::Flow::Block> flowBlockPool;
        Shader::ObjectPool<Shader::IR::Inst> instructionPool;
        Shader::ObjectPool<Shader::IR::Block> blockPool;
        std::unordered_map<u64, std::vector<u8>> guestShaderReplacements; //!< Map of guest shader hash -> replacement guest shader binary, populated at init time and must not be modified after
        std::unordered_map<u64, std::vector<u8>> hostShaderReplacements; //!< ^^ same as above but for host

        std::mutex poolMutex;
        std::filesystem::path dumpPath;
        std::mutex dumpMutex;

        std::mutex graphicsStageCacheMutex;
        std::unordered_map<GraphicsStageCacheKey, std::vector<std::unique_ptr<CachedGraphicsStage>>, GraphicsStageCacheKeyHash> graphicsStageCache;
        u64 graphicsStageCacheHits{};
        u64 graphicsStageCacheMisses{};
        u64 graphicsStageCacheEntries{};

        /**
         * @brief Called at init time to populate the shader replacements map from the input directory
         */
        void LoadShaderReplacements(std::string_view replacementDir);

        /**
         * @brief Returns the raw binary of shader replacement for the given hash, if no replacement is found the input binary is returned
         * @note This will also dump the binary to disk if dumping is enabled
         */
        span<u8> ProcessShaderBinary(bool spv, u64 hash, span<u8> binary);

      public:
        ShaderManager(const DeviceState &state, GPU &gpu, std::string_view replacementDir, std::string_view dumpDir);

        ~ShaderManager();

        /**
         * @brief Reads the header fields that affect stage compilation without performing full translation
         */
        ProgramHeaderInfo GetProgramHeaderInfo(u64 hash, span<u8> binary);

        /**
         * @brief Looks up a compiled graphics stage matching the key and current dynamic state
         * @note On a cache hit the recorded dynamic dependencies are replayed through the supplied callbacks so they are persisted by the pipeline state bundle
         */
        const CachedGraphicsStage *LookupGraphicsStage(const GraphicsStageCacheKey &key, const ConstantBufferRead &constantBufferRead, const GetTextureType &getTextureType, const GetTexelBufferNumericType &getTexelBufferNumericType);

        /**
         * @brief Stores a newly compiled graphics stage in the cache
         */
        CachedGraphicsStage *StoreGraphicsStage(GraphicsStageCacheKey key,
                                                std::vector<ShaderCacheDependency> dependencies,
                                                vk::ShaderModule module,
                                                const Shader::IR::Program &program,
                                                Shader::VaryingState rawStores,
                                                Shader::IR::Attribute rawEmulatedLayer,
                                                bool rawRequiresLayerEmulation,
                                                Shader::Backend::Bindings outgoingBindings);

        /**
         * @return A shader program that corresponds to all the supplied state including the current state of the constant buffers
         */
        Shader::IR::Program ParseGraphicsShader(const std::array<u32, 8> &postVtgShaderAttributeSkipMask, Shader::Stage stage, u64 hash, span<u8> binary, u32 baseOffset, u32 textureConstantBufferIndex, bool viewportTransformEnabled, const ConstantBufferRead &constantBufferRead, const GetTextureType &getTextureType);

        /**
         * @brief Combines the VertexA and VertexB shader programs into a single program
         * @note VertexA/VertexB shader programs must be SingleShaderProgram and not DualVertexShaderProgram
         */
        Shader::IR::Program CombineVertexShaders(Shader::IR::Program &vertexA, Shader::IR::Program &vertexB, span<u8> vertexBBinary);

        /**
         * @brief Generates a passthrough geometry shader to write gl_Layer on devices that don't support VK_EXT_shader_viewport_index_layer
         */
        Shader::IR::Program GenerateGeometryPassthroughShader(Shader::IR::Program &layerSource, Shader::OutputTopology topology);

        Shader::IR::Program ParseComputeShader(u64 hash, span<u8> binary, u32 baseOffset, u32 textureConstantBufferIndex, u32 localMemorySize, u32 sharedMemorySize, std::array<u32, 3> workgroupDimensions, const ConstantBufferRead &constantBufferRead, const GetTextureType &getTextureType);

        vk::ShaderModule CompileShader(const Shader::RuntimeInfo &runtimeInfo, Shader::IR::Program &program, Shader::Backend::Bindings &bindings, u64 hash = 0);

        void ResetPools();
    };
}
