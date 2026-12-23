#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <format>
#include <print>
#include <string>
#include <type_traits>

#include "types.hpp"

template <std::integral T>
[[nodiscard]] std::string ToHex(T value)
{
    using Unsigned = std::make_unsigned_t<T>;
    return std::format("0x{:0{}x}", static_cast<Unsigned>(value), sizeof(T) * 2);
}

template <std::size_t N>
void PrintBuffer(const std::array<Byte, N> &buffer)
{
    for (const Byte byte : buffer)
    {
        std::print("{} ", ToHex(byte));
    }
    std::print("\n");
}
