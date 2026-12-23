#include "ppu.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

namespace
{
constexpr Byte LcdcEnable = 0x80;
constexpr Byte LcdcWindowMap = 0x40;
constexpr Byte LcdcWindowEnable = 0x20;
constexpr Byte LcdcTileData = 0x10;
constexpr Byte LcdcBgMap = 0x08;
constexpr Byte LcdcSpriteSize = 0x04;
constexpr Byte LcdcSpriteEnable = 0x02;
constexpr Byte LcdcBgEnable = 0x01;

constexpr Byte StatHBlankInt = 0x08;
constexpr Byte StatVBlankInt = 0x10;
constexpr Byte StatOamInt = 0x20;
constexpr Byte StatLycInt = 0x40;
constexpr Byte StatWritableMask = 0x78;

constexpr unsigned Mode2End = 80;
constexpr unsigned Mode3End = 252;

constexpr Byte SpriteYFlip = 0x40;
constexpr Byte SpriteXFlip = 0x20;
constexpr Byte SpriteBehindBg = 0x80;
constexpr Byte SpritePalette1 = 0x10;

[[nodiscard]] constexpr Byte ApplyPalette(Byte palette, Byte color) noexcept
{
    return static_cast<Byte>((palette >> (color * 2u)) & 3u);
}
} // namespace

PPU::PPU(PpuMemory &memory) noexcept : memory_(memory) {}

void PPU::Reset() noexcept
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
    window_line_ = 0;
    frame_complete_ = false;
    lyc_coincidence_ = false;
}

void PPU::ResetPreBoot() noexcept
{
    framebuffer_.fill(0);
    lcdc_ = 0x00;
    stat_ = 0x00;
    scy_ = 0;
    scx_ = 0;
    ly_ = 0;
    lyc_ = 0;
    bgp_ = 0;
    obp0_ = 0;
    obp1_ = 0;
    wy_ = 0;
    wx_ = 0;
    mode_ = 0;
    dots_ = 0;
    window_line_ = 0;
    frame_complete_ = false;
    lyc_coincidence_ = false;
}

void PPU::Tick(unsigned cycles) noexcept
{
    if (!LcdEnabled())
    {
        ly_ = 0;
        dots_ = 0;
        mode_ = 0;
        return;
    }

    if (!lyc_coincidence_ && ly_ == lyc_)
    {
        UpdateCoincidence();
    }

    AdvanceDots(cycles);
}

void PPU::AdvanceDots(unsigned cycles) noexcept
{
    while (cycles > 0)
    {
        const bool visibleLine = ly_ < VisibleLines;
        unsigned boundary = DotsPerLine;
        if (visibleLine && dots_ < Mode2End)
        {
            boundary = Mode2End;
        }
        else if (visibleLine && dots_ < Mode3End)
        {
            boundary = Mode3End;
        }

        const unsigned remaining = boundary - dots_;
        const unsigned step = std::min(cycles, remaining);
        dots_ += step;
        cycles -= step;

        if (dots_ == Mode2End && visibleLine)
        {
            SetMode(3);
        }
        else if (dots_ == Mode3End && visibleLine)
        {
            RenderScanline(ly_);
            SetMode(0);
        }
        else if (dots_ == DotsPerLine)
        {
            EndScanline();
        }
    }
}

void PPU::EndScanline() noexcept
{
    using enum Interrupt;

    dots_ = 0;

    if (ly_ + 1 == VisibleLines)
    {
        ly_ = VisibleLines;
        UpdateCoincidence();
        frame_complete_ = true;
        memory_.RequestInterrupt(VBlank);
        SetMode(1);
        return;
    }

    if (ly_ + 1 < TotalLines)
    {
        ++ly_;
        UpdateCoincidence();
        if (ly_ < VisibleLines)
        {
            SetMode(2);
        }
        return;
    }

    // Line 153 -> line 0: start of a new frame.
    ly_ = 0;
    window_line_ = 0;
    UpdateCoincidence();
    SetMode(2);
}

void PPU::SetMode(Byte mode) noexcept
{
    using enum Interrupt;

    if (mode_ == mode)
    {
        return;
    }
    mode_ = mode;

    switch (mode)
    {
    case 0:
        if ((stat_ & StatHBlankInt) != 0)
        {
            memory_.RequestInterrupt(LcdStat);
        }
        break;
    case 1:
        if ((stat_ & StatVBlankInt) != 0)
        {
            memory_.RequestInterrupt(LcdStat);
        }
        break;
    case 2:
        if ((stat_ & StatOamInt) != 0)
        {
            memory_.RequestInterrupt(LcdStat);
        }
        break;
    default:
        break;
    }
}

void PPU::UpdateCoincidence() noexcept
{
    using enum Interrupt;

    const bool coincidence = (ly_ == lyc_);
    if (coincidence && !lyc_coincidence_)
    {
        lyc_coincidence_ = true;
        if ((stat_ & StatLycInt) != 0)
        {
            memory_.RequestInterrupt(LcdStat);
        }
    }
    else if (!coincidence)
    {
        lyc_coincidence_ = false;
    }
}

Word PPU::TileDataAddress(Byte tile, Byte row) const noexcept
{
    // LCDC bit 4: 1 = 0x8000 unsigned addressing, 0 = 0x8800 signed addressing
    // (tile 0 at 0x9000, tile 255 at 0x8800).
    if ((lcdc_ & LcdcTileData) != 0)
    {
        return static_cast<Word>(0x8000u + static_cast<unsigned>(tile) * 16u +
                                 static_cast<unsigned>(row) * 2u);
    }
    const int signedTile = static_cast<SByte>(tile);
    const int base = 0x9000 + signedTile * 16;
    return static_cast<Word>(base + static_cast<int>(row) * 2);
}

Byte PPU::FetchTilePixel(Word tileAddress, Byte bit) const noexcept
{
    const Byte low = memory_.ReadVram(tileAddress);
    const Byte high = memory_.ReadVram(static_cast<Word>(tileAddress + 1));
    return static_cast<Byte>((((high >> bit) & 1u) << 1) | ((low >> bit) & 1u));
}

Byte PPU::FetchMapPixel(Byte mapBase, Byte pixelX, Byte pixelY) const noexcept
{
    const Word mapAddress = static_cast<Word>(
        (static_cast<unsigned>(mapBase) << 8) + static_cast<unsigned>(pixelY / 8u) * 32u +
        static_cast<unsigned>(pixelX / 8u));
    const Byte tile = memory_.ReadVram(mapAddress);
    const Byte row = static_cast<Byte>(pixelY % 8u);
    const Byte bit = static_cast<Byte>(7u - (pixelX % 8u));
    return FetchTilePixel(TileDataAddress(tile, row), bit);
}

bool PPU::RenderBackgroundAndWindow(Byte line, std::span<Byte, ScreenWidth> row,
                                    std::span<Byte, ScreenWidth> bgColors) noexcept
{
    const bool bgEnabled = (lcdc_ & LcdcBgEnable) != 0;
    const bool windowEnabled =
        bgEnabled && (lcdc_ & LcdcWindowEnable) != 0 && line >= wy_ && wx_ <= 166;
    const Byte bgMapBase = (lcdc_ & LcdcBgMap) != 0 ? 0x9C : 0x98;
    const Byte windowMapBase = (lcdc_ & LcdcWindowMap) != 0 ? 0x9C : 0x98;

    for (unsigned x = 0; x < ScreenWidth; ++x)
    {
        Byte color = 0;
        if (bgEnabled)
        {
            const Byte worldX = static_cast<Byte>((x + scx_) & 0xFFu);
            const Byte worldY = static_cast<Byte>((line + scy_) & 0xFFu);
            color = FetchMapPixel(bgMapBase, worldX, worldY);
        }

        if (windowEnabled && static_cast<unsigned>(x) + 7u >= wx_)
        {
            const Byte windowX = static_cast<Byte>(x + 7u - wx_);
            color = FetchMapPixel(windowMapBase, windowX, window_line_);
        }

        bgColors[x] = color;
        row[x] = bgEnabled ? ApplyPalette(bgp_, color) : 0;
    }

    return windowEnabled;
}

// Renders one visible scanline. All VRAM/OAM accesses use full bus addresses
// (0x8000-0x9FFF for VRAM, 0xFE00-0xFE9F for OAM); PpuMemory implementations
// are responsible for masking/translating them.
void PPU::RenderScanline(Byte line) noexcept
{
    auto row = std::span<Byte, ScreenWidth>(
        framebuffer_.data() + static_cast<std::size_t>(line) * ScreenWidth, ScreenWidth);
    std::array<Byte, ScreenWidth> bgColors{};

    const bool windowEnabled = RenderBackgroundAndWindow(line, row, bgColors);
    if ((lcdc_ & LcdcSpriteEnable) != 0)
    {
        RenderSprites(line, row, bgColors);
    }
    if (windowEnabled)
    {
        ++window_line_;
    }
}

void PPU::RenderSprites(Byte line, std::span<Byte, ScreenWidth> row,
                        std::span<const Byte, ScreenWidth> bgColors) noexcept
{
    const Byte height = (lcdc_ & LcdcSpriteSize) != 0 ? 16 : 8;
    std::array<SelectedSprite, MaxSpritesPerLine> sprites{};
    std::size_t spriteCount = 0;
    const int spriteLine = static_cast<int>(line) + 16;

    for (std::size_t i = 0; i < OamEntryCount && spriteCount < MaxSpritesPerLine; ++i)
    {
        const Word oamBase = static_cast<Word>(0xFE00u + i * 4u);
        const Byte oamY = memory_.ReadOam(oamBase);
        const Byte oamX = memory_.ReadOam(static_cast<Word>(oamBase + 1));
        const int top = oamY;
        if (spriteLine < top || spriteLine >= top + height)
        {
            continue;
        }
        SelectedSprite &sprite = sprites[spriteCount++];
        sprite.x = oamX;
        sprite.tile = memory_.ReadOam(static_cast<Word>(oamBase + 2));
        sprite.flags = memory_.ReadOam(static_cast<Word>(oamBase + 3));
        sprite.row = static_cast<Byte>(spriteLine - top);
        sprite.oamIndex = static_cast<Byte>(i);
    }

    const std::span<const SelectedSprite> activeSprites(sprites.data(), spriteCount);

    for (unsigned x = 0; x < ScreenWidth; ++x)
    {
        const SelectedSprite *best = nullptr;
        const int screenX = static_cast<int>(x);
        for (const SelectedSprite &sprite : activeSprites)
        {
            const int left = static_cast<int>(sprite.x) - 8;
            if (screenX < left || screenX >= left + 8)
            {
                continue;
            }
            if (best == nullptr || sprite.x < best->x ||
                (sprite.x == best->x && sprite.oamIndex < best->oamIndex))
            {
                best = &sprite;
            }
        }
        if (best == nullptr)
        {
            continue;
        }

        const SelectedSprite &sprite = *best;
        const int left = static_cast<int>(sprite.x) - 8;
        const unsigned pixelX = static_cast<unsigned>(screenX - left);
        Byte spriteRow = sprite.row;
        Byte tileIndex = sprite.tile;
        if (height == 16)
        {
            if ((sprite.flags & SpriteYFlip) != 0)
            {
                spriteRow = static_cast<Byte>(15u - spriteRow);
            }
            tileIndex = static_cast<Byte>((sprite.tile & 0xFEu) + (spriteRow >= 8u ? 1u : 0u));
            spriteRow = static_cast<Byte>(spriteRow % 8u);
        }
        else if ((sprite.flags & SpriteYFlip) != 0)
        {
            spriteRow = static_cast<Byte>(7u - spriteRow);
        }

        const Byte bit = (sprite.flags & SpriteXFlip) != 0 ? static_cast<Byte>(pixelX)
                                                           : static_cast<Byte>(7u - pixelX);
        const Word tileAddress = static_cast<Word>(
            0x8000u + static_cast<unsigned>(tileIndex) * 16u + spriteRow * 2u);
        const Byte color = FetchTilePixel(tileAddress, bit);
        if (color == 0)
        {
            continue;
        }
        if ((sprite.flags & SpriteBehindBg) != 0 && bgColors[x] != 0)
        {
            continue;
        }
        const Byte palette = (sprite.flags & SpritePalette1) != 0 ? obp1_ : obp0_;
        row[x] = ApplyPalette(palette, color);
    }
}

Byte PPU::ReadRegister(Word address) noexcept
{
    switch (address)
    {
    case 0xFF40:
        return lcdc_;
    case 0xFF41:
        return static_cast<Byte>(0x80u | (stat_ & StatWritableMask) | (mode_ & 0x03u) |
                                 (lyc_coincidence_ ? 0x04u : 0x00u));
    case 0xFF42:
        return scy_;
    case 0xFF43:
        return scx_;
    case 0xFF44:
        return ly_;
    case 0xFF45:
        return lyc_;
    case 0xFF46:
        return 0xFF;
    case 0xFF47:
        return bgp_;
    case 0xFF48:
        return obp0_;
    case 0xFF49:
        return obp1_;
    case 0xFF4A:
        return wy_;
    case 0xFF4B:
        return wx_;
    default:
        return 0xFF;
    }
}

void PPU::WriteRegister(Word address, Byte value) noexcept
{
    switch (address)
    {
    case 0xFF40:
    {
        const Byte old = lcdc_;
        lcdc_ = value;
        const bool wasEnabled = (old & LcdcEnable) != 0;
        const bool nowEnabled = (value & LcdcEnable) != 0;
        if (wasEnabled && !nowEnabled)
        {
            ly_ = 0;
            dots_ = 0;
            mode_ = 0;
            window_line_ = 0;
            lyc_coincidence_ = false;
        }
        else if (!wasEnabled && nowEnabled)
        {
            ly_ = 0;
            dots_ = 0;
            window_line_ = 0;
            lyc_coincidence_ = false;
            frame_complete_ = false;
            SetMode(2);
            UpdateCoincidence();
        }
        break;
    }
    case 0xFF41:
        stat_ = static_cast<Byte>(value & StatWritableMask);
        break;
    case 0xFF42:
        scy_ = value;
        break;
    case 0xFF43:
        scx_ = value;
        break;
    case 0xFF44:
        // LY is read-only.
        break;
    case 0xFF45:
        lyc_ = value;
        if (LcdEnabled())
        {
            UpdateCoincidence();
        }
        break;
    case 0xFF46:
        // DMA register is handled by Bus.
        break;
    case 0xFF47:
        bgp_ = value;
        break;
    case 0xFF48:
        obp0_ = value;
        break;
    case 0xFF49:
        obp1_ = value;
        break;
    case 0xFF4A:
        wy_ = value;
        break;
    case 0xFF4B:
        wx_ = value;
        break;
    default:
        break;
    }
}

PpuState PPU::CaptureState() const noexcept
{
    PpuState state;
    state.lcdc = lcdc_;
    state.stat = stat_;
    state.scy = scy_;
    state.scx = scx_;
    state.ly = ly_;
    state.lyc = lyc_;
    state.bgp = bgp_;
    state.obp0 = obp0_;
    state.obp1 = obp1_;
    state.wy = wy_;
    state.wx = wx_;
    state.mode = mode_;
    state.dots = dots_;
    state.window_line = window_line_;
    state.frame_complete = frame_complete_;
    state.lyc_coincidence = lyc_coincidence_;
    state.framebuffer = framebuffer_;
    return state;
}

void PPU::RestoreState(const PpuState &state) noexcept
{
    lcdc_ = state.lcdc;
    stat_ = state.stat;
    scy_ = state.scy;
    scx_ = state.scx;
    ly_ = state.ly;
    lyc_ = state.lyc;
    bgp_ = state.bgp;
    obp0_ = state.obp0;
    obp1_ = state.obp1;
    wy_ = state.wy;
    wx_ = state.wx;
    mode_ = state.mode;
    dots_ = state.dots;
    window_line_ = state.window_line;
    frame_complete_ = state.frame_complete;
    lyc_coincidence_ = state.lyc_coincidence;
    framebuffer_ = state.framebuffer;
}
