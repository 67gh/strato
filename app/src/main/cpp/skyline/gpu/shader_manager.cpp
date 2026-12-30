// SPDX-License-Identifier: MPL-2.0
// Copyright © 2021 Skyline Team and Contributors (https://github.com/skyline-emu/)

#include <common/diagnostic_recorder.h>
#include <cstring>
#include <fstream>
#include <range/v3/algorithm.hpp>
#include <boost/functional/hash.hpp>
#include <gpu.h>
#include <common/settings.h>
#include <shader_compiler/common/settings.h>
#include <shader_compiler/common/log.h>
#include <shader_compiler/frontend/maxwell/translate_program.h>
#include <shader_compiler/backend/spirv/emit_spirv.h>
#include <vulkan/vulkan_raii.hpp>
#include "shader_manager.h"

static constexpr bool DumpShaders{false};

namespace Shader::Log {
    void Debug(const std::string &message) {
        skyline::AsyncLogger::LogAsync(skyline::AsyncLogger::LogLevel::Debug, std::string{message});
    }

    void Warn(const std::string &message) {
        skyline::AsyncLogger::LogAsync(skyline::AsyncLogger::LogLevel::Warning, std::string{message});
    }

    void Error(const std::string &message) {
        skyline::AsyncLogger::LogAsync(skyline::AsyncLogger::LogLevel::Error, std::string{message});
    }
}

namespace skyline::gpu {
    static u32 FloatBits(float value) {
        u32 bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    static bool RuntimeInfoEqual(const Shader::RuntimeInfo &a, const Shader::RuntimeInfo &b) {
        if (a.generic_input_types != b.generic_input_types ||
            a.previous_stage_stores.mask != b.previous_stage_stores.mask ||
            a.previous_stage_legacy_stores_mapping != b.previous_stage_legacy_stores_mapping ||
            a.convert_depth_mode != b.convert_depth_mode ||
            a.force_early_z != b.force_early_z ||
            a.tess_primitive != b.tess_primitive ||
            a.tess_spacing != b.tess_spacing ||
            a.tess_clockwise != b.tess_clockwise ||
            a.input_topology != b.input_topology ||
            a.fixed_state_point_size.has_value() != b.fixed_state_point_size.has_value() ||
            a.alpha_test_func.has_value() != b.alpha_test_func.has_value() ||
            FloatBits(a.alpha_test_reference) != FloatBits(b.alpha_test_reference) ||
            a.y_negate != b.y_negate ||
            a.glasm_use_storage_buffers != b.glasm_use_storage_buffers ||
            a.xfb_varyings.size() != b.xfb_varyings.size())
            return false;

        if (a.fixed_state_point_size && FloatBits(*a.fixed_state_point_size) != FloatBits(*b.fixed_state_point_size))
            return false;
        if (a.alpha_test_func && *a.alpha_test_func != *b.alpha_test_func)
            return false;
        for (size_t i{}; i < a.xfb_varyings.size(); i++) {
            const auto &lhs{a.xfb_varyings[i]};
            const auto &rhs{b.xfb_varyings[i]};
            if (lhs.buffer != rhs.buffer || lhs.stride != rhs.stride || lhs.offset != rhs.offset || lhs.components != rhs.components)
                return false;
        }
        return true;
    }

    static void HashCombine(size_t &seed, u64 value) {
        boost::hash_combine(seed, value);
    }

    static void HashVaryingState(size_t &seed, const Shader::VaryingState &state) {
        for (size_t word{}; word < 8; word++) {
            u64 bits{};
            for (size_t bit{}; bit < 64; bit++)
                bits |= u64(state.mask[word * 64 + bit]) << bit;
            HashCombine(seed, bits);
        }
    }

    static void HashRuntimeInfo(size_t &seed, const Shader::RuntimeInfo &info) {
        for (auto type : info.generic_input_types)
            HashCombine(seed, static_cast<u32>(type));
        HashVaryingState(seed, info.previous_stage_stores);
        HashCombine(seed, info.previous_stage_legacy_stores_mapping.size());
        for (const auto &[from, to] : info.previous_stage_legacy_stores_mapping) {
            HashCombine(seed, static_cast<u64>(from));
            HashCombine(seed, static_cast<u64>(to));
        }
        HashCombine(seed, info.convert_depth_mode);
        HashCombine(seed, info.force_early_z);
        HashCombine(seed, static_cast<u32>(info.tess_primitive));
        HashCombine(seed, static_cast<u32>(info.tess_spacing));
        HashCombine(seed, info.tess_clockwise);
        HashCombine(seed, static_cast<u32>(info.input_topology));
        HashCombine(seed, info.fixed_state_point_size.has_value());
        if (info.fixed_state_point_size)
            HashCombine(seed, FloatBits(*info.fixed_state_point_size));
        HashCombine(seed, info.alpha_test_func.has_value());
        if (info.alpha_test_func)
            HashCombine(seed, static_cast<u32>(*info.alpha_test_func));
        HashCombine(seed, FloatBits(info.alpha_test_reference));
        HashCombine(seed, info.y_negate);
        HashCombine(seed, info.glasm_use_storage_buffers);
        HashCombine(seed, info.xfb_varyings.size());
        for (const auto &varying : info.xfb_varyings) {
            HashCombine(seed, varying.buffer);
            HashCombine(seed, varying.stride);
            HashCombine(seed, varying.offset);
            HashCombine(seed, varying.components);
        }
    }

    bool GraphicsStageCacheKey::operator==(const GraphicsStageCacheKey &other) const {
        if (kind != other.kind ||
            postVtgShaderAttributeSkipMask != other.postVtgShaderAttributeSkipMask ||
            textureConstantBufferIndex != other.textureConstantBufferIndex ||
            viewportTransformEnabled != other.viewportTransformEnabled ||
            bindings.unified != other.bindings.unified ||
            bindings.uniform_buffer != other.bindings.uniform_buffer ||
            bindings.storage_buffer != other.bindings.storage_buffer ||
            bindings.texture != other.bindings.texture ||
            bindings.image != other.bindings.image ||
            bindings.texture_scaling_index != other.bindings.texture_scaling_index ||
            bindings.image_scaling_index != other.bindings.image_scaling_index ||
            stage != other.stage ||
            hash != other.hash ||
            baseOffset != other.baseOffset ||
            binaryHash != other.binaryHash ||
            binarySize != other.binarySize ||
            secondStage != other.secondStage ||
            secondHash != other.secondHash ||
            secondBaseOffset != other.secondBaseOffset ||
            secondBinaryHash != other.secondBinaryHash ||
            secondBinarySize != other.secondBinarySize ||
            geometrySourceStores.mask != other.geometrySourceStores.mask ||
            geometrySourceEmulatedLayer != other.geometrySourceEmulatedLayer ||
            geometryOutputTopology != other.geometryOutputTopology)
            return false;
        return RuntimeInfoEqual(runtimeInfo, other.runtimeInfo);
    }

    size_t GraphicsStageCacheKeyHash::operator()(const GraphicsStageCacheKey &key) const noexcept {
        size_t seed{};
        HashCombine(seed, static_cast<u32>(key.kind));
        for (auto value : key.postVtgShaderAttributeSkipMask)
            HashCombine(seed, value);
        HashCombine(seed, key.textureConstantBufferIndex);
        HashCombine(seed, key.viewportTransformEnabled);
        HashCombine(seed, key.bindings.unified);
        HashCombine(seed, key.bindings.uniform_buffer);
        HashCombine(seed, key.bindings.storage_buffer);
        HashCombine(seed, key.bindings.texture);
        HashCombine(seed, key.bindings.image);
        HashCombine(seed, key.bindings.texture_scaling_index);
        HashCombine(seed, key.bindings.image_scaling_index);
        HashCombine(seed, static_cast<u32>(key.stage));
        HashCombine(seed, key.hash);
        HashCombine(seed, key.baseOffset);
        HashCombine(seed, key.binaryHash);
        HashCombine(seed, key.binarySize);
        HashCombine(seed, static_cast<u32>(key.secondStage));
        HashCombine(seed, key.secondHash);
        HashCombine(seed, key.secondBaseOffset);
        HashCombine(seed, key.secondBinaryHash);
        HashCombine(seed, key.secondBinarySize);
        HashVaryingState(seed, key.geometrySourceStores);
        HashCombine(seed, static_cast<u64>(key.geometrySourceEmulatedLayer));
        HashCombine(seed, static_cast<u32>(key.geometryOutputTopology));
        HashRuntimeInfo(seed, key.runtimeInfo);
        return seed;
    }

    ShaderManager::DependencyRecorder::DependencyRecorder(const ConstantBufferRead &constantBufferRead, const GetTextureType &getTextureType,
                                                          const GetTexelBufferNumericType &getTexelBufferNumericType)
        : constantBufferRead{constantBufferRead}, getTextureType{getTextureType}, getTexelBufferNumericType{getTexelBufferNumericType} {}

    u32 ShaderManager::DependencyRecorder::ReadConstantBuffer(u32 index, u32 offset) {
        u64 key{(u64(index) << 32) | offset};
        if (auto it{constantBufferValues.find(key)}; it != constantBufferValues.end())
            return it->second;
        u32 value{constantBufferRead(index, offset)};
        constantBufferValues.emplace(key, value);
        dependencies.push_back({ShaderCacheDependency::Type::ConstantBufferValue, index, offset, value});
        return value;
    }

    Shader::TextureType ShaderManager::DependencyRecorder::ReadTextureType(u32 index) {
        if (auto it{textureTypes.find(index)}; it != textureTypes.end())
            return it->second;
        auto type{getTextureType(index)};
        textureTypes.emplace(index, type);
        dependencies.push_back({ShaderCacheDependency::Type::TextureType, index, 0, static_cast<u32>(type)});
        return type;
    }

    Shader::ImageNumericType ShaderManager::DependencyRecorder::ReadTexelBufferNumericType(u32 index) {
        if (auto it{texelBufferNumericTypes.find(index)}; it != texelBufferNumericTypes.end())
            return it->second;
        auto type{getTexelBufferNumericType(index)};
        texelBufferNumericTypes.emplace(index, type);
        dependencies.push_back({ShaderCacheDependency::Type::TexelBufferNumericType, index, 0, static_cast<u32>(type)});
        return type;
    }

    std::vector<ShaderCacheDependency> ShaderManager::DependencyRecorder::TakeDependencies() {
        return std::move(dependencies);
    }

    void ShaderManager::LoadShaderReplacements(std::string_view replacementDir) {
        std::filesystem::path replacementDirPath{replacementDir};
        if (std::filesystem::exists(replacementDirPath)) {
            for (const auto &entry : std::filesystem::directory_iterator{replacementDirPath}) {
                if (entry.is_regular_file()) {
                    // Parse hash from filename
                    auto path{entry.path()};
                    auto &replacementMap{path.extension().string() == ".spv" ? hostShaderReplacements : guestShaderReplacements};
                    u64 hash{std::stoull(path.stem().string(), nullptr, 16)};
                    auto it{replacementMap.insert({hash, {}})};

                    // Read file into map entry
                    std::ifstream file{entry.path(), std::ios::binary | std::ios::ate};
                    it.first->second.resize(static_cast<size_t>(file.tellg()));
                    file.seekg(0, std::ios::beg);
                    file.read(reinterpret_cast<char *>(it.first->second.data()), static_cast<std::streamsize>(it.first->second.size()));
                }
            }
        }
    }

    span<u8> ShaderManager::ProcessShaderBinary(bool spv, u64 hash, span<u8> binary) {
        skyline::diagnostics::SaveArtifact(spv ? "spirv" : "guest", hash, binary.data(), binary.size(), spv ? "spv" : "bin");
        auto &replacementMap{spv ? hostShaderReplacements : guestShaderReplacements};
        auto it{replacementMap.find(hash)};
        if (it != replacementMap.end()) {
            skyline::diagnostics::SaveArtifact(spv ? "replacement-spirv" : "replacement-guest", hash, it->second.data(), it->second.size(), spv ? "spv" : "bin");
            LOGI("Replacing shader with hash: 0x{:X}", hash);
            return it->second;
        }

        if (DumpShaders) {
            std::scoped_lock lock{dumpMutex};

            auto shaderPath{dumpPath / fmt::format("{:016X}{}", hash, spv ? ".spv" : "")};
            if (!std::filesystem::exists(shaderPath)) {
                std::ofstream file{shaderPath, std::ios::binary};
                file.write(reinterpret_cast<const char *>(binary.data()), static_cast<std::streamsize>(binary.size()));
            }
        }

        return binary;
    }

    ShaderManager::ShaderManager(const DeviceState &state, GPU &gpu, std::string_view replacementDir, std::string_view dumpDir) : gpu{gpu}, dumpPath{dumpDir} {
        LoadShaderReplacements(replacementDir);

        if constexpr (DumpShaders) {
            if (!std::filesystem::exists(dumpPath))
                std::filesystem::create_directories(dumpPath);
        }

        auto &traits{gpu.traits};
        hostTranslateInfo = Shader::HostTranslateInfo{
            .support_float16 = traits.supportsFloat16,
            .support_int64 = traits.supportsInt64,
            .needs_demote_reorder = false,
            .support_snorm_render_buffer = true,
            .support_viewport_index_layer = gpu.traits.supportsShaderViewportIndexLayer,
            .min_ssbo_alignment = traits.minimumStorageBufferAlignment,
            .support_geometry_shader_passthrough = false
        };

        constexpr u32 TegraX1WarpSize{32}; //!< The amount of threads in a warp on the Tegra X1
        profile = Shader::Profile{
            .supported_spirv = traits.supportsSpirv14 ? 0x00010400U : 0x00010000U,
            .unified_descriptor_binding = true,
            .support_descriptor_aliasing = true,
            .support_int8 = traits.supportsInt8,
            .support_int16 = traits.supportsInt16,
            .support_int64 = traits.supportsInt64,
            .support_vertex_instance_id = false,
            .support_float_controls = traits.supportsFloatControls,
            .support_separate_denorm_behavior = traits.floatControls.denormBehaviorIndependence == vk::ShaderFloatControlsIndependence::eAll,
            .support_separate_rounding_mode = traits.floatControls.roundingModeIndependence == vk::ShaderFloatControlsIndependence::eAll,
            .support_fp16_denorm_preserve = static_cast<bool>(traits.floatControls.shaderDenormPreserveFloat16),
            .support_fp32_denorm_preserve = static_cast<bool>(traits.floatControls.shaderDenormPreserveFloat32),
            .support_fp16_denorm_flush = static_cast<bool>(traits.floatControls.shaderDenormFlushToZeroFloat16),
            .support_fp32_denorm_flush = static_cast<bool>(traits.floatControls.shaderDenormFlushToZeroFloat32),
            .support_fp16_signed_zero_nan_preserve = static_cast<bool>(traits.floatControls.shaderSignedZeroInfNanPreserveFloat16),
            .support_fp32_signed_zero_nan_preserve = static_cast<bool>(traits.floatControls.shaderSignedZeroInfNanPreserveFloat32),
            .support_fp64_signed_zero_nan_preserve = static_cast<bool>(traits.floatControls.shaderSignedZeroInfNanPreserveFloat64),
            .support_explicit_workgroup_layout = false,
            .support_vote = traits.supportsSubgroupVote,
            .support_viewport_index_layer_non_geometry = traits.supportsShaderViewportIndexLayer,
            .support_viewport_mask = false,
            .support_typeless_image_loads = traits.supportsImageReadWithoutFormat,
            .support_demote_to_helper_invocation = traits.supportsShaderDemoteToHelper,
            .support_int64_atomics = traits.supportsAtomicInt64,
            .support_derivative_control = true,
            .support_geometry_shader_passthrough = false,
            .support_native_ndc = false,
            .warp_size_potentially_larger_than_guest = TegraX1WarpSize < traits.subgroupSize,
            .lower_left_origin_mode = false,
            .need_declared_frag_colors = false,
            .has_broken_spirv_position_input = traits.quirks.brokenSpirvPositionInput,
            .has_broken_spirv_subgroup_mask_vector_extract_dynamic = traits.quirks.brokenSubgroupMaskExtractDynamic,
            .has_broken_spirv_subgroup_shuffle = traits.quirks.brokenSubgroupShuffle,
            .max_subgroup_size = traits.subgroupSize,
            .has_broken_spirv_vector_access_chain = traits.quirks.brokenSpirvVectorAccessChain,
            .disable_subgroup_shuffle = *state.settings->disableSubgroupShuffle,
        };

        Shader::Settings::values = {
            #ifdef NDEBUG
            .renderer_debug = false,
            .disable_shader_loop_safety_checks = false,
            #else
            .renderer_debug = true,
            .disable_shader_loop_safety_checks = true,
            #endif
            .resolution_info = {
                .active = false,
            },
        };
    }

    ShaderManager::~ShaderManager() {
        std::vector<vk::ShaderModule> modules;
        {
            std::scoped_lock lock{graphicsStageCacheMutex};
            for (auto &[key, bucket] : graphicsStageCache)
                for (auto &entry : bucket)
                    if (entry->module)
                        modules.push_back(entry->module);
            graphicsStageCache.clear();
        }

        for (auto module : modules)
            (*gpu.vkDevice).destroyShaderModule(module, nullptr, *gpu.vkDevice.getDispatcher());
    }

    ShaderManager::ProgramHeaderInfo ShaderManager::GetProgramHeaderInfo(u64 hash, span<u8> binary) {
        // Avoid the capture/dump side effects of ProcessShaderBinary since this is called for every pipeline, including cache hits
        if (auto it{guestShaderReplacements.find(hash)}; it != guestShaderReplacements.end())
            binary = it->second;
        if (binary.size() < sizeof(Shader::ProgramHeader))
            return {};
        auto &sph{*reinterpret_cast<const Shader::ProgramHeader *>(binary.data())};
        ProgramHeaderInfo info{};
        info.outputTopology = sph.common3.output_topology;
        info.geometryPassthrough = sph.common0.geometry_passthrough != 0;
        return info;
    }

    const CachedGraphicsStage *ShaderManager::LookupGraphicsStage(const GraphicsStageCacheKey &key,
                                                                  const ConstantBufferRead &constantBufferRead,
                                                                  const GetTextureType &getTextureType,
                                                                  const GetTexelBufferNumericType &getTexelBufferNumericType) {
        std::vector<const CachedGraphicsStage *> candidates;
        {
            std::scoped_lock lock{graphicsStageCacheMutex};
            if (auto it{graphicsStageCache.find(key)}; it != graphicsStageCache.end()) {
                candidates.reserve(it->second.size());
                for (const auto &entryPtr : it->second)
                    candidates.push_back(entryPtr.get());
            }
        }

        const CachedGraphicsStage *result{};
        for (const auto *entry : candidates) {
            bool match{true};
            for (const auto &dependency : entry->dependencies) {
                u32 value{};
                try {
                    switch (dependency.type) {
                        case ShaderCacheDependency::Type::ConstantBufferValue:
                            value = constantBufferRead(dependency.index, dependency.offset);
                            break;
                        case ShaderCacheDependency::Type::TextureType:
                            value = static_cast<u32>(getTextureType(dependency.index));
                            break;
                        case ShaderCacheDependency::Type::TexelBufferNumericType:
                            value = static_cast<u32>(getTexelBufferNumericType(dependency.index));
                            break;
                    }
                } catch (...) {
                    match = false;
                    break;
                }
                if (value != dependency.value) {
                    match = false;
                    break;
                }
            }
            if (match) {
                result = entry;
                break;
            }
        }

        u64 hits{}, misses{}, entries{};
        bool log{};
        {
            std::scoped_lock lock{graphicsStageCacheMutex};
            if (result)
                graphicsStageCacheHits++;
            else
                graphicsStageCacheMisses++;
            hits = graphicsStageCacheHits;
            misses = graphicsStageCacheMisses;
            entries = graphicsStageCacheEntries;
            log = ((hits + misses) & 0xFF) == 0;
        }
        if (log)
            LOGI("Shader stage cache: {} hits, {} misses, {} entries", hits, misses, entries);
        return result;
    }

    CachedGraphicsStage *ShaderManager::StoreGraphicsStage(GraphicsStageCacheKey key,
                                                           std::vector<ShaderCacheDependency> dependencies,
                                                           vk::ShaderModule module,
                                                           const Shader::IR::Program &program,
                                                           Shader::VaryingState rawStores,
                                                           Shader::IR::Attribute rawEmulatedLayer,
                                                           bool rawRequiresLayerEmulation,
                                                           Shader::Backend::Bindings outgoingBindings) {
        auto entry{std::make_unique<CachedGraphicsStage>()};
        entry->module = module;
        entry->info = program.info;
        entry->isGeometryPassthrough = program.is_geometry_passthrough;
        entry->outputTopology = program.output_topology;
        entry->rawRequiresLayerEmulation = rawRequiresLayerEmulation;
        entry->rawEmulatedLayer = rawEmulatedLayer;
        entry->rawStores = rawStores;
        entry->dependencies = std::move(dependencies);
        entry->outgoingBindings = outgoingBindings;
        auto *result{entry.get()};

        std::scoped_lock lock{graphicsStageCacheMutex};
        graphicsStageCache[std::move(key)].push_back(std::move(entry));
        graphicsStageCacheEntries++;
        return result;
    }

    /**
     * @brief A shader environment for all graphics pipeline stages
     */
    class GraphicsEnvironment : public Shader::Environment {
      private:
        span<u8> binary;
        u32 baseOffset;
        u32 textureBufferIndex;
        bool viewportTransformEnabled;
        ShaderManager::ConstantBufferRead constantBufferRead;
        ShaderManager::GetTextureType getTextureType;

      public:
        GraphicsEnvironment(const std::array<u32, 8> &postVtgShaderAttributeSkipMask,
                            Shader::Stage pStage,
                            span<u8> pBinary, u32 baseOffset,
                            u32 textureBufferIndex,
                            bool viewportTransformEnabled,
                            ShaderManager::ConstantBufferRead constantBufferRead, ShaderManager::GetTextureType getTextureType)
            : binary{pBinary}, baseOffset{baseOffset},
              textureBufferIndex{textureBufferIndex},
              viewportTransformEnabled{viewportTransformEnabled},
              constantBufferRead{std::move(constantBufferRead)}, getTextureType{std::move(getTextureType)} {
            gp_passthrough_mask = postVtgShaderAttributeSkipMask;
            stage = pStage;
            sph = *reinterpret_cast<Shader::ProgramHeader *>(binary.data());
            start_address = baseOffset;
            is_propietary_driver = textureBufferIndex == 2;
        }

        [[nodiscard]] u64 ReadInstruction(u32 address) final {
            address -= baseOffset;
            if (binary.size() < (address + sizeof(u64)))
                throw exception("Out of bounds instruction read: 0x{:X}", address);
            return *reinterpret_cast<u64 *>(binary.data() + address);
        }

        [[nodiscard]] u32 ReadCbufValue(u32 index, u32 offset) final {
            return constantBufferRead(index, offset);
        }

        [[nodiscard]] Shader::TexturePixelFormat ReadTexturePixelFormat(u32 handle) final {
            throw exception("ReadTexturePixelFormat not implemented");
        }

        [[nodiscard]] Shader::TextureType ReadTextureType(u32 handle) final {
            return getTextureType(handle);
        }

        [[nodiscard]] u32 ReadViewportTransformState() final {
            return viewportTransformEnabled ? 1 : 0; // Only relevant for graphics shaders
        }

        [[nodiscard]] u32 TextureBoundBuffer() const final {
            return textureBufferIndex;
        }

        [[nodiscard]] u32 LocalMemorySize() const final {
            return static_cast<u32>(sph.LocalMemorySize()) + sph.common3.shader_local_memory_crs_size;
        }

        [[nodiscard]] u32 SharedMemorySize() const final {
            return 0; // Only relevant for compute shaders
        }

        [[nodiscard]] std::array<u32, 3> WorkgroupSize() const final {
            return {0, 0, 0}; // Only relevant for compute shaders
        }

        [[nodiscard]] bool HasHLEMacroState() const final {
            return stage == Shader::Stage::VertexB || stage == Shader::Stage::VertexA;
        }

        [[nodiscard]] std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32 bank, u32 offset) final {
            if (bank != 0 || !is_propietary_driver)
                return std::nullopt;

            // Replace constant buffer offsets containing draw parameters with the appropriate shader attribute, required as e.g. in the case of indirect draws the constant buffer contents won't be entirely correct for these specific parameters
            switch (offset) {
                case 0x640:
                    return Shader::ReplaceConstant::BaseVertex;
                case 0x644:
                    return Shader::ReplaceConstant::BaseInstance;
                case 0x648:
                    return Shader::ReplaceConstant::DrawID;
                default:
                    return std::nullopt;
            }
        }

        void Dump(u64 hash) final {}
    };

    /**
     * @brief A shader environment for all compute pipeline stages
     */
    class ComputeEnvironment : public Shader::Environment {
      private:
        span<u8> binary;
        u32 baseOffset;
        u32 textureBufferIndex;
        u32 localMemorySize;
        u32 sharedMemorySize;
        std::array<u32, 3> workgroupDimensions;
        ShaderManager::ConstantBufferRead constantBufferRead;
        ShaderManager::GetTextureType getTextureType;

      public:
        ComputeEnvironment(span<u8> pBinary,
                           u32 baseOffset,
                           u32 textureBufferIndex,
                           u32 localMemorySize, u32 sharedMemorySize,
                           std::array<u32, 3> workgroupDimensions,
                           ShaderManager::ConstantBufferRead constantBufferRead, ShaderManager::GetTextureType getTextureType)
            : binary{pBinary},
              baseOffset{baseOffset},
              textureBufferIndex{textureBufferIndex},
              localMemorySize{localMemorySize},
              sharedMemorySize{sharedMemorySize},
              workgroupDimensions{workgroupDimensions},
              constantBufferRead{std::move(constantBufferRead)},
              getTextureType{std::move(getTextureType)} {
            stage = Shader::Stage::Compute;
            start_address = baseOffset;
            is_propietary_driver = textureBufferIndex == 2;
        }

        [[nodiscard]] u64 ReadInstruction(u32 address) final {
            address -= baseOffset;
            if (binary.size() < (address + sizeof(u64)))
                throw exception("Out of bounds instruction read: 0x{:X}", address);
            return *reinterpret_cast<u64 *>(binary.data() + address);
        }

        [[nodiscard]] u32 ReadCbufValue(u32 index, u32 offset) final {
            return constantBufferRead(index, offset);
        }

        [[nodiscard]] Shader::TexturePixelFormat ReadTexturePixelFormat(u32 handle) final {
            throw exception("ReadTexturePixelFormat not implemented");
        }

        [[nodiscard]] Shader::TextureType ReadTextureType(u32 handle) final {
            return getTextureType(handle);
        }

        [[nodiscard]] u32 ReadViewportTransformState() final {
            return 0; // Only relevant for graphics shaders
        }

        [[nodiscard]] u32 TextureBoundBuffer() const final {
            return textureBufferIndex;
        }

        [[nodiscard]] u32 LocalMemorySize() const final {
            return localMemorySize;
        }

        [[nodiscard]] u32 SharedMemorySize() const final {
            return sharedMemorySize;
        }

        [[nodiscard]] std::array<u32, 3> WorkgroupSize() const final {
            return workgroupDimensions;
        }

        [[nodiscard]] bool HasHLEMacroState() const final {
            return false;
        }

        [[nodiscard]] std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32 bank, u32 offset) final {
            return std::nullopt;
        }

        void Dump(u64 hash) final {}
    };


    /**
     * @brief A shader environment for VertexB during combination as it only requires the shader header and no higher level context
     */
    class VertexBEnvironment : public Shader::Environment {
      public:
        explicit VertexBEnvironment(span<u8> binary) {
            sph = *reinterpret_cast<Shader::ProgramHeader *>(binary.data());
            stage = Shader::Stage::VertexB;
        }

        [[nodiscard]] u64 ReadInstruction(u32 address) final {
            throw exception("Not implemented");
        }

        [[nodiscard]] u32 ReadCbufValue(u32 index, u32 offset) final {
            throw exception("Not implemented");
        }

        [[nodiscard]] Shader::TextureType ReadTextureType(u32 handle) final {
            throw exception("Not implemented");
        }

        [[nodiscard]] Shader::TexturePixelFormat ReadTexturePixelFormat(u32 handle) final {
            throw exception("Not implemented");
        }

        [[nodiscard]] u32 ReadViewportTransformState() final {
            throw exception("Not implemented");
        }

        [[nodiscard]] u32 TextureBoundBuffer() const final {
            throw exception("Not implemented");
        }

        [[nodiscard]] u32 LocalMemorySize() const final {
            return static_cast<u32>(sph.LocalMemorySize()) + sph.common3.shader_local_memory_crs_size;
        }

        [[nodiscard]] u32 SharedMemorySize() const final {
            return 0; // Only relevant for compute shaders
        }

        [[nodiscard]] std::array<u32, 3> WorkgroupSize() const final {
            return {0, 0, 0}; // Only relevant for compute shaders
        }

        [[nodiscard]] bool HasHLEMacroState() const final {
            return false;
        }

        [[nodiscard]] std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32 bank, u32 offset) final {
            return std::nullopt;
        }

        void Dump(u64 hash) final {}
    };

    Shader::IR::Program ShaderManager::ParseGraphicsShader(const std::array<u32, 8> &postVtgShaderAttributeSkipMask,
                                                           Shader::Stage stage,
                                                           u64 hash, span<u8> binary, u32 baseOffset,
                                                           u32 textureConstantBufferIndex,
                                                           bool viewportTransformEnabled,
                                                           const ConstantBufferRead &constantBufferRead, const GetTextureType &getTextureType) {
        binary = ProcessShaderBinary(false, hash, binary);

        std::scoped_lock lock{poolMutex};

        GraphicsEnvironment environment{postVtgShaderAttributeSkipMask, stage, binary, baseOffset, textureConstantBufferIndex, viewportTransformEnabled, constantBufferRead, getTextureType};
        Shader::Maxwell::Flow::CFG cfg{environment, flowBlockPool, Shader::Maxwell::Location{static_cast<u32>(baseOffset + sizeof(Shader::ProgramHeader))}};
        return  Shader::Maxwell::TranslateProgram(instructionPool, blockPool, environment, cfg, hostTranslateInfo);
    }

    Shader::IR::Program ShaderManager::CombineVertexShaders(Shader::IR::Program &vertexA, Shader::IR::Program &vertexB, span<u8> vertexBBinary) {
        std::scoped_lock lock{poolMutex};

        VertexBEnvironment env{vertexBBinary};
        return Shader::Maxwell::MergeDualVertexPrograms(vertexA, vertexB, env);
    }

    Shader::IR::Program ShaderManager::GenerateGeometryPassthroughShader(Shader::IR::Program &layerSource, Shader::OutputTopology topology) {
        std::scoped_lock lock{poolMutex};

        return Shader::Maxwell::GenerateGeometryPassthrough(instructionPool, blockPool, hostTranslateInfo, layerSource, topology);
    }

    Shader::IR::Program ShaderManager::ParseComputeShader(u64 hash, span<u8> binary, u32 baseOffset,
                                                          u32 textureConstantBufferIndex,
                                                          u32 localMemorySize, u32 sharedMemorySize,
                                                          std::array<u32, 3> workgroupDimensions,
                                                          const ConstantBufferRead &constantBufferRead, const GetTextureType &getTextureType) {
        binary = ProcessShaderBinary(false, hash, binary);

        std::scoped_lock lock{poolMutex};

        ComputeEnvironment environment{binary, baseOffset, textureConstantBufferIndex, localMemorySize, sharedMemorySize, workgroupDimensions, constantBufferRead, getTextureType};
        Shader::Maxwell::Flow::CFG cfg{environment, flowBlockPool, Shader::Maxwell::Location{static_cast<u32>(baseOffset)}};
        return Shader::Maxwell::TranslateProgram(instructionPool, blockPool, environment, cfg, hostTranslateInfo);
    }

    vk::ShaderModule ShaderManager::CompileShader(const Shader::RuntimeInfo &runtimeInfo, Shader::IR::Program &program, Shader::Backend::Bindings &bindings, u64 hash) {
        std::scoped_lock lock{poolMutex};

        if (program.info.loads.Legacy() || program.info.stores.Legacy())
            Shader::Maxwell::ConvertLegacyToGeneric(program, runtimeInfo);

        if (skyline::diagnostics::ShaderCaptureEnabled()) {
            try {
                auto ir = Shader::IR::DumpProgram(program);
                skyline::diagnostics::SaveArtifact("ir", hash, ir.data(), ir.size(), "txt");
            } catch (...) { skyline::diagnostics::Event("shader_ir_capture_failed", hash); }
        }
        skyline::diagnostics::Operation diagnosticOperation("shader_compile",hash,skyline::diagnostics::Timing::Shader);
        skyline::diagnostics::Event("shader_compile_begin", hash);
        try {
            auto spirvEmitted{Shader::Backend::SPIRV::EmitSPIRV(profile, runtimeInfo, program, bindings)};
            auto spirv{ProcessShaderBinary(true, hash, span<u32>{spirvEmitted}.cast<u8>()).cast<u32>()};

            vk::ShaderModuleCreateInfo createInfo{
                .pCode = spirv.data(),
                .codeSize = spirv.size_bytes(),
            };

            auto module=(*gpu.vkDevice).createShaderModule(createInfo, nullptr, *gpu.vkDevice.getDispatcher());
            diagnosticOperation.Finish(0,"shader_module_created");
            return module;
        } catch (const std::exception &error) {
            skyline::diagnostics::Event("shader_compile_failed",hash,0,0,error.what());
            throw;
        }
    }

    void ShaderManager::ResetPools() {
        std::scoped_lock lock{poolMutex};

        instructionPool.ReleaseContents();
        blockPool.ReleaseContents();
        flowBlockPool.ReleaseContents();
    }
}
