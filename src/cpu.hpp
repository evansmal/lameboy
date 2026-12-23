#pragma once

#include "memory.hpp"
#include "types.hpp"

struct Flags
{
    bool zero = false;
    bool subtract = false;
    bool half_carry = false;
    bool carry = false;
};

struct Registers
{
    Word sp = 0;
    Word pc = 0;
    Byte a = 0;
    Byte b = 0;
    Byte c = 0;
    Byte d = 0;
    Byte e = 0;
    Byte f = 0;
    Byte h = 0;
    Byte l = 0;
};

class CPU
{
public:
    Registers registers;
    bool ime = false;
    bool halted = false;
    bool stopped = false;

    CPU();
    void Reset();

    // Execute one instruction (or service a pending interrupt). Returns T-cycles consumed.
    unsigned Step(Memory &memory);

private:
    bool ei_pending_ = false;
    bool halt_bug_ = false;
};
