#pragma once

#include <cstdint>
#include <utility>

using Byte = std::uint8_t;
using Word = std::uint16_t;
using SByte = std::int8_t;

static_assert(sizeof(Byte) == 1);
static_assert(sizeof(Word) == 2);

enum class Interrupt : Byte
{
    VBlank = 0,
    LcdStat = 1,
    Timer = 2,
    Serial = 3,
    Joypad = 4,
};

[[nodiscard]] constexpr Byte InterruptMask(Interrupt interrupt) noexcept
{
    return static_cast<Byte>(1u << std::to_underlying(interrupt));
}
