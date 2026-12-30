#!/usr/bin/env python3
"""Exercise the graphics texel-buffer numeric-type specialization and stage cache dependency.
Only surrounding GPU types are replaced with narrow test doubles; the production
specialization, variant matching and shader-cache validation code is extracted verbatim.
"""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / 'app/src/main/cpp/skyline'
SHADER_INFO = ROOT / 'app/libraries/shader-compiler/shader_info.h'


def extract(text, marker):
    start = text.index(marker)
    opening = text.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


def run(name, code):
    with tempfile.TemporaryDirectory(prefix='strato-graphics-texel-') as tmp:
        directory = Path(tmp)
        source = directory / (name + '.cpp')
        source.write_text(code)
        exe = directory / name
        args = [
            os.environ.get('CXX', 'g++'), '-std=c++20', '-O1', '-g',
            '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
            '-fPIE', '-pie', str(source), '-o', str(exe),
        ]
        compile_result = subprocess.run(args, capture_output=True, text=True)
        if compile_result.returncode:
            raise RuntimeError(name + ' compile failed:\n' + compile_result.stderr[:6000])
        result = subprocess.run(
            [str(exe)], capture_output=True, text=True, timeout=30,
            env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0', 'UBSAN_OPTIONS': 'halt_on_error=1'},
        )
        if result.returncode:
            raise RuntimeError(name + ' failed:\n' + result.stdout[-2000:] + result.stderr[-4000:])
        print(result.stdout.strip())


HEADER = r'''
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;
template<class... Args> std::runtime_error exception(const char *, Args...) { return std::runtime_error("error"); }
namespace Shader {
enum class ImageFormat : u32 { Typeless, R8_UINT, R8_SINT, R16_UINT, R16_SINT, R32_UINT, R32G32_UINT, R32G32B32A32_UINT };
enum class ImageNumericType : u32 { UnsignedInt, SignedInt, Float };
enum class TextureType : u32 { Color1D };
'''


def graphics_test():
    shader_info = SHADER_INFO.read_text()
    pipeline_h = (SRC / 'gpu/interconnect/maxwell_3d/pipeline_manager.h').read_text()
    pipeline_cpp = (SRC / 'gpu/interconnect/maxwell_3d/pipeline_manager.cpp').read_text()
    descriptors = extract(shader_info, 'struct TextureBufferDescriptor') + ';\n'
    descriptors += extract(shader_info, 'struct ImageBufferDescriptor') + ';\n'
    descriptors += '''
struct Info {
    std::vector<TextureBufferDescriptor> texture_buffer_descriptors;
    std::vector<ImageBufferDescriptor> image_buffer_descriptors;
};
}
'''
    production_descriptors = extract(pipeline_h, 'struct UniformTexelBufferDesc') + ';\n'
    production_descriptors += extract(pipeline_h, 'struct StorageTexelBufferDesc') + ';\n'

    mocks = r'''
namespace engine { constexpr size_t ShaderStageCount = 5; }
struct InterconnectContext {};
struct Textures {
    std::vector<Shader::ImageNumericType> types;
    Shader::ImageNumericType GetTexelBufferNumericType(InterconnectContext &, u32 index) {
        return types.at(index);
    }
};
union BindlessHandle {
    u32 raw;
    struct {
        u32 textureIndex : 20;
        u32 samplerIndex : 12;
    };
};
struct ConstantBuffer { u32 handle{}; };
using ConstantBufferSet = std::array<std::array<ConstantBuffer, 4>, engine::ShaderStageCount>;
static BindlessHandle ReadBindlessHandle(InterconnectContext &, auto &cbufs, const auto &desc, size_t arrayIdx) {
    return {.raw = cbufs.at(desc.cbuf_index).handle + static_cast<u32>(arrayIdx)};
}
struct DescriptorInfo {
    struct Stage {
        std::vector<UniformTexelBufferDesc> uniformTexelBufferDescs;
        std::vector<StorageTexelBufferDesc> storageTexelBufferDescs;
    };
    std::array<Stage, engine::ShaderStageCount> stages;
};
struct Pipeline {
    u8 stageMask{};
    DescriptorInfo descriptorInfo;
    bool MatchesTexelTypes(InterconnectContext &ctx, Textures &textures, ConstantBufferSet &constantBuffers) const;
};
'''
    specialisation = 'template<typename ReadConstantBuffer, typename GetNumericType>\n' + \
                     extract(pipeline_cpp, 'static void SpecialiseTexelBufferNumericTypes')
    matches = extract(pipeline_cpp, 'bool Pipeline::MatchesTexelTypes(')
    test_main = r'''
int main() {
    using Type = Shader::ImageNumericType;
    using Format = Shader::ImageFormat;

    // Descriptor specialization reads primary/secondary handles and only updates formatless storage descriptors.
    Shader::Info info;
    Shader::TextureBufferDescriptor sampled{};
    sampled.has_secondary = true;
    sampled.cbuf_index = 2;
    sampled.cbuf_offset = 16;
    sampled.shift_left = 4;
    sampled.secondary_cbuf_index = 3;
    sampled.secondary_cbuf_offset = 24;
    sampled.secondary_shift_left = 8;
    sampled.count = 1;
    sampled.size_shift = 2;
    info.texture_buffer_descriptors.push_back(sampled);

    Shader::ImageBufferDescriptor typeless{};
    typeless.format = Format::Typeless;
    typeless.cbuf_index = 1;
    typeless.cbuf_offset = 8;
    typeless.count = 1;
    typeless.size_shift = 2;
    typeless.numeric_type = Type::UnsignedInt;
    info.image_buffer_descriptors.push_back(typeless);

    Shader::ImageBufferDescriptor typed{};
    typed.format = Format::R32G32B32A32_UINT;
    typed.cbuf_index = 1;
    typed.cbuf_offset = 40;
    typed.count = 1;
    typed.size_shift = 2;
    typed.numeric_type = Type::Float;
    info.image_buffer_descriptors.push_back(typed);

    std::vector<std::pair<std::pair<u32, u32>, u32>> reads = {
        {{2, 16}, 3}, {{3, 24}, 5}, {{1, 8}, 0x12345},
    };
    size_t readCount = 0;
    auto readConstantBuffer = [&](u32 index, u32 offset) -> u32 {
        ++readCount;
        for (const auto &[key, value] : reads)
            if (key.first == index && key.second == offset)
                return value;
        assert(false && "unexpected constant buffer read");
        return 0;
    };
    size_t numericCount = 0;
    auto getNumericType = [&](u32 handle) -> Type {
        ++numericCount;
        if (handle == ((3U << 4) | (5U << 8)))
            return Type::SignedInt;
        if (handle == 0x12345)
            return Type::Float;
        assert(false && "unexpected texel buffer handle");
        return Type::Float;
    };
    SpecialiseTexelBufferNumericTypes(info, readConstantBuffer, getNumericType);
    assert(readCount == 3 && numericCount == 2);
    assert(info.texture_buffer_descriptors[0].numeric_type == Type::SignedInt);
    assert(info.image_buffer_descriptors[0].numeric_type == Type::Float);
    assert(info.image_buffer_descriptors[1].numeric_type == Type::Float); // Typed descriptors are untouched.

    // Graphics variant matching must inspect every element of sampled and formatless storage descriptors.
    Pipeline pipeline{};
    pipeline.stageMask = 1;
    ConstantBufferSet cbufs{};
    Textures textures{};
    textures.types.resize(32, Type::UnsignedInt);
    InterconnectContext ctx{};

    Shader::TextureBufferDescriptor uniformSource{};
    uniformSource.numeric_type = Type::UnsignedInt;
    uniformSource.cbuf_index = 0;
    uniformSource.count = 2;
    uniformSource.size_shift = 1;
    pipeline.descriptorInfo.stages[0].uniformTexelBufferDescs.emplace_back(uniformSource);
    cbufs[0][0].handle = 10;
    assert(pipeline.MatchesTexelTypes(ctx, textures, cbufs));
    textures.types[11] = Type::SignedInt;
    assert(!pipeline.MatchesTexelTypes(ctx, textures, cbufs));
    textures.types[11] = Type::UnsignedInt;
    assert(pipeline.MatchesTexelTypes(ctx, textures, cbufs));

    Shader::ImageBufferDescriptor storageSource{};
    storageSource.format = Format::Typeless;
    storageSource.numeric_type = Type::Float;
    storageSource.cbuf_index = 1;
    storageSource.count = 1;
    storageSource.size_shift = 2;
    pipeline.descriptorInfo.stages[0].storageTexelBufferDescs.emplace_back(storageSource);
    cbufs[0][1].handle = 20;
    textures.types[20] = Type::UnsignedInt;
    assert(!pipeline.MatchesTexelTypes(ctx, textures, cbufs));
    textures.types[20] = Type::Float;
    assert(pipeline.MatchesTexelTypes(ctx, textures, cbufs));
    storageSource.format = Format::R32_UINT;
    pipeline.descriptorInfo.stages[0].storageTexelBufferDescs[0] = StorageTexelBufferDesc{storageSource};
    textures.types[20] = Type::UnsignedInt;
    assert(pipeline.MatchesTexelTypes(ctx, textures, cbufs)); // Typed storage texel buffers ignore TIC type.

    // Inactive stages are not queried.
    textures.types[20] = Type::SignedInt;
    storageSource.format = Format::Typeless;
    pipeline.descriptorInfo.stages[1].storageTexelBufferDescs.emplace_back(storageSource);
    cbufs[1][1].handle = 20;
    assert(pipeline.MatchesTexelTypes(ctx, textures, cbufs));
    pipeline.stageMask = 3;
    assert(!pipeline.MatchesTexelTypes(ctx, textures, cbufs));
    pipeline.stageMask = 1;

    std::cout << "PASS: graphics texel buffer numeric specialization and variant matching\n";
}
'''
    run('graphics_texel', HEADER + descriptors + production_descriptors + mocks + specialisation + '\n' + matches + test_main)


def stage_cache_test():
    shader_manager_h = (SRC / 'gpu/shader_manager.h').read_text()
    shader_manager_cpp = (SRC / 'gpu/shader_manager.cpp').read_text()
    shader_namespace = r'''
namespace Shader {
enum class ImageFormat : u32 { Typeless };
enum class ImageNumericType : u32 { UnsignedInt, SignedInt, Float };
enum class TextureType : u32 { Color1D };
}
'''
    dependency = extract(shader_manager_h, 'struct ShaderCacheDependency') + ';\n'
    recorder_class = extract(shader_manager_h, 'class DependencyRecorder') + ';\n'
    constructor_marker = 'ShaderManager::DependencyRecorder::DependencyRecorder('
    constructor_start = shader_manager_cpp.index(constructor_marker)
    constructor = shader_manager_cpp[constructor_start:]
    constructor = constructor[:constructor.index('\n\n')]
    recorder_methods = constructor + '\n' + '\n'.join(
        extract(shader_manager_cpp, marker)
        for marker in [
            'u32 ShaderManager::DependencyRecorder::ReadConstantBuffer(',
            'Shader::TextureType ShaderManager::DependencyRecorder::ReadTextureType(',
            'Shader::ImageNumericType ShaderManager::DependencyRecorder::ReadTexelBufferNumericType(',
            'std::vector<ShaderCacheDependency> ShaderManager::DependencyRecorder::TakeDependencies(',
        ]
    )
    lookup = extract(shader_manager_cpp, 'const CachedGraphicsStage *ShaderManager::LookupGraphicsStage(')

    mocks = r'''
static int logCount = 0;
#define LOGI(...) (++logCount)
struct CachedGraphicsStage {
    std::vector<ShaderCacheDependency> dependencies;
};
struct GraphicsStageCacheKey {
    int value{};
    bool operator==(const GraphicsStageCacheKey &) const = default;
};
struct GraphicsStageCacheKeyHash {
    size_t operator()(const GraphicsStageCacheKey &) const noexcept { return 0; }
};
struct ShaderManager {
    using ConstantBufferRead = std::function<u32(u32 index, u32 offset)>;
    using GetTextureType = std::function<Shader::TextureType(u32 handle)>;
    using GetTexelBufferNumericType = std::function<Shader::ImageNumericType(u32 handle)>;
'''
    manager_tail = r'''
    std::mutex graphicsStageCacheMutex;
    std::unordered_map<GraphicsStageCacheKey, std::vector<std::unique_ptr<CachedGraphicsStage>>, GraphicsStageCacheKeyHash> graphicsStageCache;
    u64 graphicsStageCacheHits{};
    u64 graphicsStageCacheMisses{};
    u64 graphicsStageCacheEntries{};

    const CachedGraphicsStage *LookupGraphicsStage(const GraphicsStageCacheKey &key,
                                                   const ConstantBufferRead &constantBufferRead,
                                                   const GetTextureType &getTextureType,
                                                   const GetTexelBufferNumericType &getTexelBufferNumericType);
};
'''
    test_main = r'''
int main() {
    using Type = Shader::ImageNumericType;

    ShaderManager::ConstantBufferRead constantBufferRead = [](u32, u32) -> u32 { return 7; };
    ShaderManager::GetTextureType getTextureType = [](u32) -> Shader::TextureType { return Shader::TextureType::Color1D; };
    ShaderManager::GetTexelBufferNumericType getTexelBufferNumericType =
        [](u32 handle) -> Type { return handle == 0x12345 ? Type::UnsignedInt : Type::Float; };
    ShaderManager::DependencyRecorder recorder{constantBufferRead, getTextureType, getTexelBufferNumericType};
    assert(recorder.ReadConstantBuffer(4, 12) == 7);
    assert(recorder.ReadConstantBuffer(4, 12) == 7);
    (void)recorder.ReadTextureType(0x12345);
    assert(recorder.ReadTexelBufferNumericType(0x12345) == Type::UnsignedInt);
    assert(recorder.ReadTexelBufferNumericType(0x12345) == Type::UnsignedInt);
    assert(recorder.ReadTexelBufferNumericType(0x12346) == Type::Float);
    auto dependencies = recorder.TakeDependencies();
    assert(dependencies.size() == 4);
    assert(dependencies[0].type == ShaderCacheDependency::Type::ConstantBufferValue);
    assert(dependencies[1].type == ShaderCacheDependency::Type::TextureType);
    assert(dependencies[2].type == ShaderCacheDependency::Type::TexelBufferNumericType);
    assert(dependencies[2].index == 0x12345 && dependencies[2].value == static_cast<u32>(Type::UnsignedInt));
    assert(dependencies[3].type == ShaderCacheDependency::Type::TexelBufferNumericType);
    assert(dependencies[3].index == 0x12346 && dependencies[3].value == static_cast<u32>(Type::Float));

    ShaderManager manager;
    GraphicsStageCacheKey key{42};
    auto entry = std::make_unique<CachedGraphicsStage>();
    entry->dependencies.push_back({ShaderCacheDependency::Type::TexelBufferNumericType, 0x12345, 0, static_cast<u32>(Type::UnsignedInt)});
    auto *entryPtr = entry.get();
    manager.graphicsStageCache[key].push_back(std::move(entry));

    size_t calls = 0;
    auto numericType = [&](u32 handle) -> Type {
        ++calls;
        assert(handle == 0x12345);
        return Type::UnsignedInt;
    };
    auto unexpectedConstantBuffer = [](u32, u32) -> u32 { assert(false); return 0; };
    auto unexpectedTextureType = [](u32) -> Shader::TextureType { assert(false); return Shader::TextureType::Color1D; };
    auto constantBuffer = unexpectedConstantBuffer;
    auto textureType = unexpectedTextureType;
    assert(manager.LookupGraphicsStage(key, constantBuffer, textureType, numericType) == entryPtr);
    assert(calls == 1 && manager.graphicsStageCacheHits == 1 && manager.graphicsStageCacheMisses == 0);

    auto wrongNumericType = [&](u32 handle) -> Type { ++calls; assert(handle == 0x12345); return Type::SignedInt; };
    assert(manager.LookupGraphicsStage(key, constantBuffer, textureType, wrongNumericType) == nullptr);
    assert(calls == 2 && manager.graphicsStageCacheMisses == 1);

    auto throwingNumericType = [&](u32) -> Type { ++calls; throw std::runtime_error("missing TIC"); };
    assert(manager.LookupGraphicsStage(key, constantBuffer, textureType, throwingNumericType) == nullptr);
    assert(calls == 3 && manager.graphicsStageCacheMisses == 2);

    std::cout << "PASS: shader stage cache records and validates texel buffer numeric type dependencies\n";
}
'''
    source = HEADER.split('namespace Shader {')[0] + shader_namespace + dependency + \
             mocks + recorder_class + manager_tail + \
             recorder_methods + '\n' + lookup + test_main
    run('stage_cache', source)


if __name__ == '__main__':
    graphics_test()
    stage_cache_test()
