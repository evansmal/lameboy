#include "system.hpp"

#include <utility>

System::System(Cartridge cartridge)
    : bus_(std::move(cartridge)),
      cpu_()
{
    Reset();
}

void System::Reset() noexcept
{
    bus_.Reset();
    cpu_.Reset();
    instruction_count_ = 0;
}

unsigned System::Step() noexcept
{
    const unsigned cycles = cpu_.Step(bus_);
    bus_.Tick(cycles);
    ++instruction_count_;
    return cycles;
}

void System::RunFrame()
{
    PPU &ppu = bus_.GetPPU();
    ppu.ClearFrameComplete();
    while (!ppu.FrameComplete())
    {
        static_cast<void>(Step());
    }
    ppu.ClearFrameComplete();
}

void System::RunFrames(unsigned count)
{
    for (unsigned frame = 0; frame < count; ++frame)
    {
        RunFrame();
    }
}
