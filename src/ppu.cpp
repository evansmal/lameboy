#include "ppu.hpp"

// TEMPORARY STUB - replaced by implementation.
PPU::PPU(PpuMemory &memory) : memory_(memory) {}

void PPU::Reset()
{
    framebuffer_.fill(0);
    lcdc_ = 0x91;
    stat_ = 0x85;
    scy_ = 0;
    scx_ = 0;
    ly_ = 0;
    lyc_ = 0;
    bgp_ = 0xFC;
    obp0_ = 0xFF;
    obp1_ = 0xFF;
    wy_ = 0;
    wx_ = 0;
    mode_ = 2;
    dots_ = 0;
    frame_complete_ = false;
    lyc_coincidence_ = false;
}

void PPU::Tick(unsigned cycles)
{
    dots_ += cycles;
    if (dots_ >= 70224)
    {
        dots_ -= 70224;
        frame_complete_ = true;
    }
}

Byte PPU::ReadRegister(Word)
{
    return 0xFF;
}

void PPU::WriteRegister(Word, Byte) {}

void PPU::UpdateMode() {}
void PPU::RenderScanline(Byte) {}
