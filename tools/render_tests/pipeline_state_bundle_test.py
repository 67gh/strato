#!/usr/bin/env python3
"""Exercise the production pipeline state bundle serialisation on the host.

The container/range types are replaced by minimal test doubles; the bundle
implementation and header are included verbatim after stripping their includes.
"""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / 'app/src/main/cpp/skyline'


def strip_includes_and_pragma(text):
    return '\n'.join(
        line for line in text.splitlines()
        if not line.startswith('#include') and not line.startswith('#pragma')
    )


def run(code):
    with tempfile.TemporaryDirectory(prefix='strato-bundle-') as tmp:
        directory = Path(tmp)
        source = directory / 'bundle.cpp'
        exe = directory / 'bundle'
        source.write_text(code)
        args = [
            os.environ.get('CXX', 'g++'), '-std=c++20', '-O1', '-g',
            '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
            '-fPIE', '-pie', str(source), '-o', str(exe),
        ]
        compile_result = subprocess.run(args, capture_output=True, text=True)
        if compile_result.returncode:
            raise RuntimeError('bundle compile failed:\n' + compile_result.stderr[:8000])
        result = subprocess.run(
            [str(exe)], capture_output=True, text=True, timeout=30,
            env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0', 'UBSAN_OPTIONS': 'halt_on_error=1'},
        )
        if result.returncode:
            raise RuntimeError('bundle failed:\n' + result.stdout[-2000:] + result.stderr[-4000:])
        print(result.stdout.strip())


def main():
    header = strip_includes_and_pragma(
        (SRC / 'gpu/interconnect/common/pipeline_state_bundle.h').read_text()
    )
    implementation = strip_includes_and_pragma(
        (SRC / 'gpu/interconnect/common/pipeline_state_bundle.cpp').read_text()
    )
    preamble = r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;

namespace boost::container {
template<typename T, size_t N>
using small_vector = std::vector<T>;
}

namespace skyline {
template<typename T>
struct span {
    T *ptr{};
    size_t count{};

    span() = default;
    span(T *p, size_t c) : ptr{p}, count{c} {}
    template<typename U, size_t N>
    span(U (&arr)[N]) : ptr{arr}, count{N} {}
    template<typename U, size_t N>
    span(std::array<U, N> &arr) : ptr{arr.data()}, count{N} {}
    template<typename U, size_t N>
    span(const std::array<U, N> &arr) : ptr{const_cast<T *>(reinterpret_cast<const T *>(arr.data()))}, count{N} {}
    template<typename U>
    span(std::vector<U> &vec) : ptr{vec.data()}, count{vec.size()} {}
    template<typename U>
    span(const std::vector<U> &vec) : ptr{const_cast<T *>(reinterpret_cast<const T *>(vec.data()))}, count{vec.size()} {}
    template<typename U, size_t N>
    span(std::vector<U> &vec, size_t c) : ptr{vec.data()}, count{c} {}
    template<typename U, size_t N>
    span(const std::vector<U> &vec, size_t c) : ptr{const_cast<T *>(reinterpret_cast<const T *>(vec.data()))}, count{c} {}
    template<typename U>
    span(std::vector<U> &&) = delete;
    template<typename U>
    span(span<U> other) : ptr{reinterpret_cast<T *>(other.ptr)}, count{other.size_bytes() / sizeof(T)} {}

    T *data() const { return ptr; }
    size_t size() const { return count; }
    size_t size_bytes() const { return count * sizeof(T); }
    T *begin() const { return ptr; }
    T *end() const { return ptr + count; }
    T &operator[](size_t i) const { return ptr[i]; }
    T *operator->() const { return ptr; }

    span subspan(size_t offset) const { return {ptr + offset, count - offset}; }
    span subspan(size_t offset, size_t length) const { return {ptr + offset, length}; }

    template<typename U>
    U &as() const {
        assert(size_bytes() >= sizeof(U));
        return *reinterpret_cast<U *>(ptr);
    }

    template<typename U>
    span<U> cast() const {
        assert(size_bytes() % sizeof(U) == 0);
        return {reinterpret_cast<U *>(ptr), size_bytes() / sizeof(U)};
    }

    template<typename U>
    void copy_from(const U &source) {
        auto data = source.data();
        auto bytes = source.size() * sizeof(*data);
        if constexpr (requires { source.size_bytes(); })
            bytes = source.size_bytes();
        assert(size_bytes() >= bytes);
        if (bytes)
            std::memcpy(ptr, data, bytes);
    }

    template<typename U>
    void copy_from(const span<U> &source) {
        assert(size_bytes() >= source.size_bytes());
        if (source.size_bytes())
            std::memcpy(ptr, source.data(), source.size_bytes());
    }
};
template<typename U> span(std::vector<U> &) -> span<U>;
template<typename U> span(const std::vector<U> &) -> span<const U>;
template<typename U, size_t N> span(std::array<U, N> &) -> span<U>;
template<typename U, size_t N> span(const std::array<U, N> &) -> span<const U>;
template<typename U, size_t N> span(U (&)[N]) -> span<U>;

template<typename... Args>
std::runtime_error exception(const char *, Args...) { return std::runtime_error("error"); }

namespace ranges {
template<typename Range, typename Fn>
void for_each(Range &range, Fn fn) { std::for_each(range.begin(), range.end(), fn); }
template<typename Range, typename Fn>
auto find_if(Range &range, Fn fn) { return std::find_if(range.begin(), range.end(), fn); }
}

namespace Shader {
enum class TextureType : u32 { Color1D, Color2D };
enum class ImageNumericType : u32 { UnsignedInt, SignedInt, Float };
}

struct ShaderBinary {
    std::vector<u8> binary;
    u32 baseOffset{};
};

static u64 XXH64(const void *data, size_t size, u64 seed) {
    u64 hash{seed ^ 0x9e3779b97f4a7c15ULL};
    auto bytes = static_cast<const u8 *>(data);
    for (size_t i{}; i < size; i++)
        hash = (hash ^ bytes[i]) * 0x100000001b3ULL;
    return hash;
}

}
'''
    # The bundle class is declared inside skyline::gpu::interconnect, so it needs to
    # be placed after that namespace's dependencies are visible. Shader and
    # ShaderBinary are looked up from the enclosing skyline scope above.
    test_main = r'''
int main() {
    using namespace skyline::gpu::interconnect;
    namespace Shader = skyline::Shader;
    struct Key { u32 a[4]; } key{{0x11223344, 0x55667788, 0x99aabbcc, 0xddeeff00}};

    std::filesystem::path path = std::filesystem::temp_directory_path() / L"strato_bundle_roundtrip.bin";
    {
        PipelineStateBundle bundle;
        bundle.Reset(key);
        bundle.AddConstantBufferValue(1, 3, 12, 0xdeadbeef);
        bundle.AddTextureType(7, Shader::TextureType::Color2D);
        bundle.AddTexelBufferNumericType(0x1234, Shader::ImageNumericType::UnsignedInt);
        bundle.AddTexelBufferNumericType(0x1235, Shader::ImageNumericType::SignedInt);
        bundle.AddTexelBufferNumericType(0x1236, Shader::ImageNumericType::Float);
        bundle.SetShaderBinary(0, {{1, 2, 3, 4}, 0x1000});
        bundle.SetShaderBinary(2, {{5, 6}, 0x2000});

        std::ofstream out{path, std::ios::binary};
        bundle.Serialise(out);
        out.close();

        assert(bundle.LookupTexelBufferNumericType(0x1234) == Shader::ImageNumericType::UnsignedInt);
        assert(bundle.LookupTexelBufferNumericType(0x1235) == Shader::ImageNumericType::SignedInt);
        assert(bundle.LookupTexelBufferNumericType(0x1236) == Shader::ImageNumericType::Float);
        bool threw{};
        try {
            (void)bundle.LookupTexelBufferNumericType(0x9999);
        } catch (const std::exception &) {
            threw = true;
        }
        assert(threw);

        // Resetting must clear old numeric type entries.
        bundle.Reset(key);
        threw = false;
        try {
            (void)bundle.LookupTexelBufferNumericType(0x1234);
        } catch (const std::exception &) {
            threw = true;
        }
        assert(threw);
    }

    {
        PipelineStateBundle loaded;
        std::ifstream in{path, std::ios::binary};
        assert(loaded.Deserialise(in));
        assert(loaded.LookupTexelBufferNumericType(0x1234) == Shader::ImageNumericType::UnsignedInt);
        assert(loaded.LookupTexelBufferNumericType(0x1235) == Shader::ImageNumericType::SignedInt);
        assert(loaded.LookupTexelBufferNumericType(0x1236) == Shader::ImageNumericType::Float);
        assert(loaded.LookupTextureType(7) == Shader::TextureType::Color2D);
        assert(loaded.LookupConstantBufferValue(1, 3, 12) == 0xdeadbeef);
        auto k = loaded.GetKey<Key>();
        assert(k.a[0] == key.a[0] && k.a[1] == key.a[1] && k.a[2] == key.a[2] && k.a[3] == key.a[3]);
        auto stage0 = loaded.GetShaderBinary(0);
        assert(stage0.baseOffset == 0x1000 && stage0.binary == (std::vector<u8>{1, 2, 3, 4}));
        auto stage2 = loaded.GetShaderBinary(2);
        assert(stage2.baseOffset == 0x2000 && stage2.binary == (std::vector<u8>{5, 6}));
        assert(!loaded.Deserialise(in)); // EOF
    }
    std::filesystem::remove(path);
    std::cout << "PASS: pipeline state bundle persists texel buffer numeric types and clears them on reset\n";
}
'''
    run(preamble + header + '\n' + implementation + '\n' + test_main)


if __name__ == '__main__':
    main()
