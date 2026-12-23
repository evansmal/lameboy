#pragma once

#include "types.hpp"

class Memory
{
public:
    virtual ~Memory() = default;
    virtual Byte Read(Word address) noexcept = 0;
    virtual void Write(Word address, Byte value) noexcept = 0;
    // Advance peripherals by `cycles` T-cycles. Default no-op keeps simple
    // test memories focused on CPU state only.
    virtual void Tick(unsigned /*cycles*/) noexcept {}
    // Advance one CPU machine cycle. Defaults to Tick(); Bus overrides this
    // to apply CPU/M-cycle ordering rules such as OAM DMA startup delay.
    virtual void TickCpuCycle(unsigned cycles) noexcept { Tick(cycles); }
};
