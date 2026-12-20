// Minimal stand-in for skyline/common.h used only to unit test astc_decoder.cpp outside the project
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

typedef uint8_t u8;
typedef int32_t i32;
typedef uint32_t u32;

namespace skyline {
    class exception : public std::runtime_error {
      public:
        template<typename... Args>
        exception(const char *message, Args &&...) : std::runtime_error(message) {}
    };
}

namespace util {
    template<typename Type>
    requires std::is_integral_v<Type>
    constexpr Type DivideCeil(Type dividend, Type divisor) {
        return (dividend + divisor - 1) / divisor;
    }
}
