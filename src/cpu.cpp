#include "cpu.hpp"

// TEMPORARY STUB - replaced by implementation.
CPU::CPU()
{
    Reset();
}

void CPU::Reset()
{
    registers = {};
    registers.pc = 0x0100;
    registers.sp = 0xFFFE;
    registers.a = 0x01;
    registers.f = 0xB0;
    registers.b = 0x00;
    registers.c = 0x13;
    registers.d = 0x00;
    registers.e = 0xD8;
    registers.h = 0x01;
    registers.l = 0x4D;
    ime = false;
    halted = false;
    stopped = false;
}

unsigned CPU::Step(Memory &)
{
    return 4;
}
