#pragma once

#include "types.hpp"

class Memory
{
public:
    virtual ~Memory() = default;
    virtual Byte Read(Word address) = 0;
    virtual void Write(Word address, Byte value) = 0;
};
