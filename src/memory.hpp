#pragma once

#include "types.hpp"

class Memory
{
public:
    virtual ~Memory() = default;
    virtual Byte Read(Word address) noexcept = 0;
    virtual void Write(Word address, Byte value) noexcept = 0;
};
