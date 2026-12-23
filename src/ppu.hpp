#pragma once

#include <array>
#include <cstddef>
#include <span>

#include "state.hpp"
#include "types.hpp"

class PpuMemory
{
public:
    virtual ~PpuMemory() = default;
    virtual Byte ReadVram(Word address) noexcept = 0;
    virtual Byte ReadOam(Word address) noexcept = 0;
    virtual void RequestInterrupt(Interrupt interrupt) noexcept = 0;
};

class PPU
{
public:
    static constexpr unsigned ScreenWidth = 160;
    static constexpr unsigned ScreenHeight = 144;
    using Framebuffer = std::array<Byte, ScreenWidth * ScreenHeight>;

    explicit PPU(PpuMemory &memory) noexcept;

    // Post-boot DMG state (LCD enabled, standard palettes and scroll).
    void Reset() noexcept;
    // Powered-off power-on state (LCD disabled, zeroed palettes/scroll, blank
    // white framebuffer).
    void ResetPreBoot() noexcept;

    // Advance the PPU by `cycles` T-cycles.
    void Tick(unsigned cycles) noexcept;

    // Memory-mapped registers FF40-FF4B. FF46 (DMA) is handled by Bus.
    Byte ReadRegister(Word address) noexcept;
    void WriteRegister(Word address, Byte value) noexcept;

    [[nodiscard]] bool FrameComplete() const noexcept { return frame_complete_; }
    void ClearFrameComplete() noexcept { frame_complete_ = false; }

    [[nodiscard]] const Framebuffer &GetFramebuffer() const noexcept { return framebuffer_; }

    [[nodiscard]] Byte Ly() const noexcept { return ly_; }
    [[nodiscard]] Byte Mode() const noexcept { return mode_; }
    [[nodiscard]] bool LcdEnabled() const noexcept { return (lcdc_ & 0x80) != 0; }
    [[nodiscard]] Byte Lcdc() const noexcept { return lcdc_; }
    [[nodiscard]] bool Coincidence() const noexcept { return lyc_coincidence_; }
    [[nodiscard]] unsigned Dots() const noexcept { return dots_; }
    [[nodiscard]] Byte WindowLine() const noexcept { return window_line_; }
    [[nodiscard]] Byte LcdcRegister() const noexcept { return lcdc_; }
    [[nodiscard]] Byte StatRegister() const noexcept { return stat_; }

    [[nodiscard]] PpuState CaptureState() const noexcept;
    void RestoreState(const PpuState &state) noexcept;

private:
    static constexpr unsigned DotsPerLine = 456;
    static constexpr Byte VisibleLines = 144;
    static constexpr Byte TotalLines = 154;
    static constexpr std::size_t MaxSpritesPerLine = 10;
    static constexpr std::size_t OamEntryCount = 40;

    struct SelectedSprite
    {
        Byte x = 0;
        Byte tile = 0;
        Byte flags = 0;
        Byte row = 0;
        Byte oamIndex = 0;
    };

    void SetMode(Byte mode) noexcept;
    void UpdateCoincidence() noexcept;
    void AdvanceDots(unsigned cycles) noexcept;
    void EndScanline() noexcept;
    void RenderScanline(Byte line) noexcept;
    [[nodiscard]] bool RenderBackgroundAndWindow(Byte line, std::span<Byte, ScreenWidth> row,
                                                 std::span<Byte, ScreenWidth> bgColors) noexcept;
    void RenderSprites(Byte line, std::span<Byte, ScreenWidth> row,
                       std::span<const Byte, ScreenWidth> bgColors) noexcept;
    [[nodiscard]] Word TileDataAddress(Byte tile, Byte row) const noexcept;
    [[nodiscard]] Byte FetchTilePixel(Word tileAddress, Byte bit) const noexcept;
    [[nodiscard]] Byte FetchMapPixel(Byte mapBase, Byte pixelX, Byte pixelY) const noexcept;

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
    Byte window_line_ = 0;
    bool frame_complete_ = false;
    bool lyc_coincidence_ = false;
};
