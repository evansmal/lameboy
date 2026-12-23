#pragma once

#include <cstdint>

using Byte = uint8_t;
using Word = uint16_t;
using SByte = int8_t;

enum class Interrupt : Byte
{
    VBlank = 0,
    LcdStat = 1,
    Timer = 2,
    Serial = 3,
    Joypad = 4,
};

inline Byte InterruptMask(Interrupt interrupt)
{
    return static_cast<Byte>(1u << static_cast<Byte>(interrupt));
}
