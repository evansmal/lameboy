#pragma once

#include <array>

#include "types.hpp"

class PpuMemory
{
public:
    virtual ~PpuMemory() = default;
    virtual Byte ReadVram(Word address) = 0;
    virtual Byte ReadOam(Word address) = 0;
    virtual void RequestInterrupt(Interrupt interrupt) = 0;
};

class PPU
{
public:
    static constexpr unsigned ScreenWidth = 160;
    static constexpr unsigned ScreenHeight = 144;
    using Framebuffer = std::array<Byte, ScreenWidth * ScreenHeight>;

    explicit PPU(PpuMemory &memory);

    void Reset();

    // Advance the PPU by `cycles` T-cycles.
    void Tick(unsigned cycles);

    // Memory-mapped registers FF40-FF4B. FF46 (DMA) is handled by Bus.
    Byte ReadRegister(Word address);
    void WriteRegister(Word address, Byte value);

    [[nodiscard]] bool FrameComplete() const { return frame_complete_; }
    void ClearFrameComplete() { frame_complete_ = false; }

    [[nodiscard]] const Framebuffer &GetFramebuffer() const { return framebuffer_; }

    [[nodiscard]] Byte Ly() const { return ly_; }
    [[nodiscard]] Byte Mode() const { return mode_; }
    [[nodiscard]] bool LcdEnabled() const { return (lcdc_ & 0x80) != 0; }
    [[nodiscard]] Byte Lcdc() const { return lcdc_; }

private:
    void UpdateMode();
    void RenderScanline(Byte line);

    PpuMemory &memory_;
    Framebuffer framebuffer_{};

    Byte lcdc_ = 0x91;
    Byte stat_ = 0x85;
    Byte scy_ = 0;
    Byte scx_ = 0;
    Byte ly_ = 0;
    Byte lyc_ = 0;
    Byte bgp_ = 0xFC;
    Byte obp0_ = 0xFF;
    Byte obp1_ = 0xFF;
    Byte wy_ = 0;
    Byte wx_ = 0;

    Byte mode_ = 2;
    unsigned dots_ = 0;
    bool frame_complete_ = false;
    bool lyc_coincidence_ = false;
};
