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
    [[nodiscard]] bool BlocksCpuOamAccess() const noexcept
    {
        if (!LcdEnabled())
        {
            return false;
        }
        if (mode_ == 2 || mode_ == 3)
        {
            return true;
        }
        // OAM reads are already blocked during the M-cycle before mode 2
        // starts, while LY has advanced but the reported mode is still 0.
        return mode_ == 0 && ly_incremented_ && ly_ < VisibleLines;
    }
    // On DMG, OAM writes are allowed during the final M-cycle of mode 2
    // (the OAM scan completes just before mode 3 begins).
    [[nodiscard]] bool BlocksCpuOamWriteAccess() const noexcept
    {
        if (!LcdEnabled())
        {
            return false;
        }
        if (mode_ == 3)
        {
            return true;
        }
        return mode_ == 2 && dots_ + 4 < Mode2End;
    }
    [[nodiscard]] bool BlocksCpuVramAccess() const noexcept
    {
        if (!LcdEnabled())
        {
            return false;
        }
        if (mode_ == 3)
        {
            return true;
        }
        // On DMG, VRAM reads are blocked during the final M-cycle of mode 2,
        // while VRAM writes remain allowed until mode 3 starts.
        return mode_ == 2 && dots_ + 4 >= Mode2End;
    }
    [[nodiscard]] bool BlocksCpuVramWriteAccess() const noexcept
    {
        return LcdEnabled() && mode_ == 3;
    }
    [[nodiscard]] bool StatLine() const noexcept { return stat_line_; }

    [[nodiscard]] PpuState CaptureState() const noexcept;
    void RestoreState(const PpuState &state) noexcept;

private:
    static constexpr unsigned DotsPerLine = 456;
    // Mode 2 is fixed at 80 dots. Mode 3 is modelled as 12 initial fetch dots
    // plus 160 pixel dots, plus (SCX & 7) fine-scroll dots and per-OBJ fetch
    // and BG-fetch-wait penalties (see ComputeSpritePenalty):
    //   mode3 = 172 + (SCX & 7) + obj_penalties
    // Mode 0 fills the remainder of the 456-dot scanline.
    static constexpr unsigned Mode2End = 80;
    // LY advances one M-cycle (4 dots) before the end of every scanline.
    static constexpr unsigned LyIncrementDot = 452;
    static constexpr unsigned Mode3BaseDots = 172;
    static constexpr unsigned Mode3InitialFetchDots = 12;
    static constexpr unsigned Mode3FineScrollMax = 7;
    static constexpr unsigned Mode3SpritePenaltyDots = 6;
    static constexpr unsigned Mode3SpriteTilePenaltyOffset = 3;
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
        Byte height = 8;
    };

    void SetMode(Byte mode) noexcept;
    void UpdateCoincidence() noexcept;
    void UpdateStatLine(bool mode2Pulse = false) noexcept;
    void AdvanceDots(unsigned cycles) noexcept;
    void EndScanline() noexcept;
    void AdvanceLy() noexcept;

    void StartScanline() noexcept;
    void SelectSpritesForLine(Byte line) noexcept;
    [[nodiscard]] unsigned ComputeSpritePenalty() const noexcept;
    void RenderNextPixel() noexcept;
    void RenderPixelsUntil(unsigned elapsed) noexcept;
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
    bool stat_line_ = false;
    // When enabled from the LCD-off state the first scanline starts in mode 0
    // (rather than mode 2) and moves straight to mode 3 at dot 80.
    bool first_line_after_enable_ = false;
    // Tracks the early LY increment at dot 452 of the current scanline.
    bool ly_incremented_ = false;

    // Incremental mode 3 rendering state.
    std::array<SelectedSprite, MaxSpritesPerLine> selected_sprites_{};
    std::size_t selected_sprite_count_ = 0;
    std::array<unsigned, ScreenWidth> pixel_due_{};
    unsigned next_pixel_ = 0;
    unsigned mode3_end_ = 0;
    Byte render_line_ = 0;
    bool window_shown_this_line_ = false;
};
