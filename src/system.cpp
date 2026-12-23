#include "system.hpp"

#include <utility>

System::System(Cartridge cartridge)
    : bus_(std::move(cartridge)),
      cpu_()
{
    Reset();
}

void System::Reset()
{
    cpu_.Reset();
}

unsigned System::Step()
{
    const unsigned cycles = cpu_.Step(bus_);
    bus_.Tick(cycles);
    ++instruction_count_;
    return cycles;
}

void System::RunFrame()
{
    auto &ppu = bus_.GetPPU();
    ppu.ClearFrameComplete();
    while (!ppu.FrameComplete())
    {
        Step();
    }
    ppu.ClearFrameComplete();
}

void System::RunFrames(unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
    {
        RunFrame();
    }
}
