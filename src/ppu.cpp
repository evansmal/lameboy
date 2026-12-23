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
    stat_line_ = false;
    first_line_after_enable_ = false;
    ly_incremented_ = false;
    selected_sprite_count_ = 0;
    next_pixel_ = 0;
    mode3_end_ = 0;
    render_line_ = 0;
    window_shown_this_line_ = false;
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
    first_line_after_enable_ = false;
    ly_incremented_ = false;
}

void PPU::Tick(unsigned cycles) noexcept
{
    if (!LcdEnabled())
    {
        ly_ = 0;
        dots_ = 0;
        mode_ = 0;
        stat_line_ = false;
        first_line_after_enable_ = false;
        ly_incremented_ = false;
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
        unsigned boundary = DotsPerLine;
        const bool lyPending =
            !ly_incremented_ && ly_ < TotalLines - 1 && dots_ < LyIncrementDot;
        if (lyPending)
        {
            boundary = std::min(boundary, LyIncrementDot);
        }

        const bool visibleLine = ly_ < VisibleLines;
        if (visibleLine && mode_ == 2 && dots_ < Mode2End)
        {
            boundary = std::min(boundary, Mode2End);
        }
        else if (visibleLine && mode_ == 3 && dots_ < mode3_end_)
        {
            boundary = std::min(boundary, mode3_end_);
        }
        else if (visibleLine && mode_ == 0 && first_line_after_enable_ &&
                 dots_ < Mode2End)
        {
            boundary = std::min(boundary, Mode2End);
        }

        unsigned step = 0;
        if (boundary > dots_)
        {
            step = std::min(cycles, boundary - dots_);
            dots_ += step;
            cycles -= step;
        }

        bool processed = false;
        if (!ly_incremented_ && ly_ < TotalLines - 1 && dots_ >= LyIncrementDot)
        {
            AdvanceLy();
            processed = true;
        }

        if (dots_ >= DotsPerLine)
        {
            EndScanline();
            continue;
        }

        if (ly_ < VisibleLines && mode_ == 2 && dots_ >= Mode2End)
        {
            StartScanline();
            SetMode(3);
            processed = true;
        }
        else if (ly_ < VisibleLines && mode_ == 0 && first_line_after_enable_ &&
                 dots_ >= Mode2End)
        {
            StartScanline();
            SetMode(3);
            first_line_after_enable_ = false;
            processed = true;
        }
        else if (ly_ < VisibleLines && mode_ == 3 && dots_ >= mode3_end_)
        {
            RenderPixelsUntil(dots_ - Mode2End);
            while (next_pixel_ < ScreenWidth)
            {
                RenderNextPixel();
                ++next_pixel_;
            }
            if (window_shown_this_line_)
            {
                ++window_line_;
                window_shown_this_line_ = false;
            }
            SetMode(0);
            processed = true;
        }

        if (mode_ == 3 && ly_ < VisibleLines)
        {
            const unsigned elapsed = dots_ > Mode2End ? dots_ - Mode2End : 0u;
            RenderPixelsUntil(elapsed);
        }

        if (step == 0 && !processed)
        {
            break;
        }
    }
}

void PPU::AdvanceLy() noexcept
{
    ly_incremented_ = true;
    if (ly_ < TotalLines - 1)
    {
        ly_ = static_cast<Byte>(ly_ + 1);
    }
    // The LY register advances one M-cycle before the mode 2 transition, and
    // the LY=LYC comparator result is not republished until the line start.
    lyc_coincidence_ = false;
    UpdateStatLine();
}

void PPU::EndScanline() noexcept
{
    using enum Interrupt;

    const bool wasIncremented = ly_incremented_;
    ly_incremented_ = false;
    dots_ = 0;

    // Line 153 is the only scanline whose LY value was not advanced at dot
    // 452; reaching its end starts a new frame.
    if (ly_ == TotalLines - 1 && !wasIncremented)
    {
        ly_ = 0;
        window_line_ = 0;
        lyc_coincidence_ = (ly_ == lyc_);
        SetMode(2);
        return;
    }

    if (ly_ == VisibleLines && wasIncremented)
    {
        // Line 143 ended: enter VBlank.
        lyc_coincidence_ = (ly_ == lyc_);
        frame_complete_ = true;
        mode_ = 1;
        memory_.RequestInterrupt(VBlank);
        // DMG quirk: enabling the mode 2 OAM STAT source also raises the STAT
        // interrupt at the start of VBlank (line 144).
        UpdateStatLine(true);
        UpdateStatLine(false);
        return;
    }

    if (ly_ < VisibleLines)
    {
        lyc_coincidence_ = (ly_ == lyc_);
        SetMode(2);
        return;
    }

    // VBlank scanlines 144-152 (and the start of line 153).
    lyc_coincidence_ = (ly_ == lyc_);
    mode_ = 1;
    UpdateStatLine();
}

void PPU::SetMode(Byte mode) noexcept
{
    if (mode_ == mode)
    {
        return;
    }
    mode_ = mode;
    UpdateStatLine();
}

void PPU::UpdateCoincidence() noexcept
{
    lyc_coincidence_ = (ly_ == lyc_);
    UpdateStatLine();
}

void PPU::UpdateStatLine(bool mode2Pulse) noexcept
{
    // Shared, edge-triggered STAT interrupt line. A rising edge requests one
    // LCD STAT interrupt. Recomputing the line while it is already high (for
    // example, writing STAT or enabling a second source) does not retrigger
    // the interrupt until every enabled condition becomes false first.
    const bool condition =
        LcdEnabled() &&
        (((mode_ == 0) && (stat_ & StatHBlankInt) != 0) ||
         ((mode_ == 1) && (stat_ & StatVBlankInt) != 0) ||
         (((mode_ == 2) || mode2Pulse) && (stat_ & StatOamInt) != 0) ||
         (lyc_coincidence_ && (stat_ & StatLycInt) != 0));

    if (condition && !stat_line_)
    {
        memory_.RequestInterrupt(Interrupt::LcdStat);
    }
    stat_line_ = condition;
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

void PPU::SelectSpritesForLine(Byte line) noexcept
{
    selected_sprite_count_ = 0;
    const Byte height = (lcdc_ & LcdcSpriteSize) != 0 ? 16 : 8;
    const int spriteLine = static_cast<int>(line) + 16;

    for (std::size_t i = 0; i < OamEntryCount && selected_sprite_count_ < MaxSpritesPerLine; ++i)
    {
        const Word oamBase = static_cast<Word>(0xFE00u + i * 4u);
        const Byte oamY = memory_.ReadOam(oamBase);
        const int top = oamY;
        if (spriteLine < top || spriteLine >= top + height)
        {
            continue;
        }
        SelectedSprite &sprite = selected_sprites_[selected_sprite_count_++];
        sprite.x = memory_.ReadOam(static_cast<Word>(oamBase + 1));
        sprite.tile = memory_.ReadOam(static_cast<Word>(oamBase + 2));
        sprite.flags = memory_.ReadOam(static_cast<Word>(oamBase + 3));
        sprite.row = static_cast<Byte>(spriteLine - top);
        sprite.oamIndex = static_cast<Byte>(i);
        sprite.height = height;
    }
}

unsigned PPU::ComputeSpritePenalty() const noexcept
{
    // Each visible OBJ first pays a 6-dot tile fetch. The first OBJ touching a
    // given BG/window tile also waits for that tile's ongoing BG fetch to
    // finish: (pixels right of the OBJ's leftmost pixel) - 2 dots.
    // The constant 3-dot offset accounts for the DMG PPU/CPU dot phase.
    struct TimingSprite
    {
        int x = 0;
        unsigned oamIndex = 0;
    };

    std::array<TimingSprite, MaxSpritesPerLine> sprites{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < selected_sprite_count_; ++i)
    {
        if (selected_sprites_[i].x >= 168)
        {
            continue;
        }
        sprites[count].x = static_cast<int>(selected_sprites_[i].x);
        sprites[count].oamIndex = selected_sprites_[i].oamIndex;
        ++count;
    }
    if (count == 0)
    {
        return 0;
    }

    std::sort(sprites.begin(), sprites.begin() + static_cast<std::ptrdiff_t>(count),
              [](const TimingSprite &a, const TimingSprite &b) noexcept {
                  if (a.x != b.x)
                  {
                      return a.x < b.x;
                  }
                  return a.oamIndex < b.oamIndex;
              });

    struct TileId
    {
        int tile = 0;
        bool window = false;
    };
    std::array<TileId, MaxSpritesPerLine> considered{};
    std::size_t consideredCount = 0;
    unsigned penalty = 0;

    const bool bgEnabled = (lcdc_ & LcdcBgEnable) != 0;
    const bool windowOnLine = bgEnabled && (lcdc_ & LcdcWindowEnable) != 0 &&
                              ly_ >= wy_ && wx_ <= 166;
    for (std::size_t i = 0; i < count; ++i)
    {
        penalty += Mode3SpritePenaltyDots;
        const int screenX = sprites[i].x - 8;
        int coordinate = 0;
        bool isWindow = false;
        if (windowOnLine && screenX + 7 >= static_cast<int>(wx_))
        {
            isWindow = true;
            coordinate = screenX + 7 - static_cast<int>(wx_);
        }
        else
        {
            coordinate = screenX + static_cast<int>(scx_);
        }
        int tile = coordinate / 8;
        int offset = coordinate % 8;
        if (offset < 0)
        {
            offset += 8;
            --tile;
        }

        bool alreadyConsidered = false;
        for (std::size_t j = 0; j < consideredCount; ++j)
        {
            if (considered[j].tile == tile && considered[j].window == isWindow)
            {
                alreadyConsidered = true;
                break;
            }
        }
        if (!alreadyConsidered)
        {
            considered[consideredCount++] = TileId{tile, isWindow};
            int tileDelay = 0;
            if (sprites[i].x == 0)
            {
                tileDelay = 5;
            }
            else
            {
                tileDelay = (7 - offset) - 2;
                if (tileDelay < 0)
                {
                    tileDelay = 0;
                }
            }
            penalty += static_cast<unsigned>(tileDelay);
        }
    }

    if (penalty > Mode3SpriteTilePenaltyOffset)
    {
        penalty -= Mode3SpriteTilePenaltyOffset;
    }
    else
    {
        penalty = 0;
    }
    return penalty;
}

void PPU::StartScanline() noexcept
{
    render_line_ = ly_;
    next_pixel_ = 0;
    window_shown_this_line_ = false;
    SelectSpritesForLine(ly_);

    const unsigned fineScroll = scx_ & Mode3FineScrollMax;
    const bool spritesEnabled = (lcdc_ & LcdcSpriteEnable) != 0;
    const unsigned spritePenalty = spritesEnabled ? ComputeSpritePenalty() : 0u;
    mode3_end_ = Mode2End + Mode3BaseDots + fineScroll + spritePenalty;

    // Schedule each pixel within mode 3. Pixels normally take one dot each
    // after the initial 12-dot fetch; the SCX fine offset delays the stream,
    // and each selected sprite adds a 6-dot fetch pause near its X position.
    std::array<Byte, ScreenWidth> penaltyAtX{};
    if (spritesEnabled)
    {
        for (std::size_t i = 0; i < selected_sprite_count_; ++i)
        {
            const int left = static_cast<int>(selected_sprites_[i].x) - 8;
            if (left >= static_cast<int>(ScreenWidth))
            {
                continue;
            }
            const unsigned clampedLeft = left < 0 ? 0u : static_cast<unsigned>(left);
            penaltyAtX[clampedLeft] =
                static_cast<Byte>(penaltyAtX[clampedLeft] + Mode3SpritePenaltyDots);
        }
    }

    unsigned penalty = 0;
    for (unsigned x = 0; x < ScreenWidth; ++x)
    {
        penalty += penaltyAtX[x];
        pixel_due_[x] = Mode3InitialFetchDots + fineScroll + x + penalty;
    }
}

void PPU::RenderPixelsUntil(unsigned elapsed) noexcept
{
    while (next_pixel_ < ScreenWidth && pixel_due_[next_pixel_] <= elapsed)
    {
        RenderNextPixel();
        ++next_pixel_;
    }
}

void PPU::RenderNextPixel() noexcept
{
    const unsigned x = next_pixel_;
    const bool bgEnabled = (lcdc_ & LcdcBgEnable) != 0;
    Byte rawBgColor = 0;
    Byte shade = 0;

    if (bgEnabled)
    {
        const Byte worldX = static_cast<Byte>((x + scx_) & 0xFFu);
        const Byte worldY = static_cast<Byte>((render_line_ + scy_) & 0xFFu);
        const Byte bgMapBase = (lcdc_ & LcdcBgMap) != 0 ? 0x9C : 0x98;
        rawBgColor = FetchMapPixel(bgMapBase, worldX, worldY);
        shade = ApplyPalette(bgp_, rawBgColor);
    }

    const bool windowEnabled = bgEnabled && (lcdc_ & LcdcWindowEnable) != 0 &&
                               render_line_ >= wy_ && wx_ <= 166;
    if (windowEnabled && x + 7u >= wx_)
    {
        const Byte windowX = static_cast<Byte>(x + 7u - wx_);
        const Byte windowMapBase = (lcdc_ & LcdcWindowMap) != 0 ? 0x9C : 0x98;
        rawBgColor = FetchMapPixel(windowMapBase, windowX, window_line_);
        shade = ApplyPalette(bgp_, rawBgColor);
        window_shown_this_line_ = true;
    }

    if ((lcdc_ & LcdcSpriteEnable) != 0)
    {
        const SelectedSprite *best = nullptr;
        const int screenX = static_cast<int>(x);
        for (std::size_t i = 0; i < selected_sprite_count_; ++i)
        {
            const SelectedSprite &sprite = selected_sprites_[i];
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

        if (best != nullptr)
        {
            const SelectedSprite &sprite = *best;
            const int left = static_cast<int>(sprite.x) - 8;
            const unsigned pixelX = static_cast<unsigned>(screenX - left);
            Byte spriteRow = sprite.row;
            Byte tileIndex = sprite.tile;
            if (sprite.height == 16)
            {
                if ((sprite.flags & SpriteYFlip) != 0)
                {
                    spriteRow = static_cast<Byte>(15u - spriteRow);
                }
                tileIndex =
                    static_cast<Byte>((sprite.tile & 0xFEu) + (spriteRow >= 8u ? 1u : 0u));
                spriteRow = static_cast<Byte>(spriteRow % 8u);
            }
            else if ((sprite.flags & SpriteYFlip) != 0)
            {
                spriteRow = static_cast<Byte>(7u - spriteRow);
            }

            const Byte bit = (sprite.flags & SpriteXFlip) != 0
                                 ? static_cast<Byte>(pixelX)
                                 : static_cast<Byte>(7u - pixelX);
            const Word tileAddress = static_cast<Word>(
                0x8000u + static_cast<unsigned>(tileIndex) * 16u +
                static_cast<unsigned>(spriteRow) * 2u);
            const Byte color = FetchTilePixel(tileAddress, bit);
            if (color != 0 &&
                !((sprite.flags & SpriteBehindBg) != 0 && rawBgColor != 0))
            {
                const Byte palette = (sprite.flags & SpritePalette1) != 0 ? obp1_ : obp0_;
                shade = ApplyPalette(palette, color);
            }
        }
    }

    framebuffer_[static_cast<std::size_t>(render_line_) * ScreenWidth + x] = shade;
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
            // The LY=LYC comparison flag is retained while the LCD is off.
            first_line_after_enable_ = false;
            ly_incremented_ = false;
            selected_sprite_count_ = 0;
            next_pixel_ = 0;
            window_shown_this_line_ = false;
            UpdateStatLine();
        }
        else if (!wasEnabled && nowEnabled)
        {
            const bool hadCoincidence = lyc_coincidence_;
            ly_ = 0;
            dots_ = 0;
            window_line_ = 0;
            frame_complete_ = false;
            first_line_after_enable_ = true;
            ly_incremented_ = false;
            selected_sprite_count_ = 0;
            next_pixel_ = 0;
            window_shown_this_line_ = false;
            lyc_coincidence_ = (ly_ == lyc_);
            // The first scanline after enabling the LCD starts in mode 0 and
            // moves directly to mode 3 at dot 80.
            mode_ = 0;
            // If the comparison flag was already set and stays set across the
            // LCD off/on cycle, the LYC STAT source does not create a rising
            // edge (STAT blocking).
            if (hadCoincidence && lyc_coincidence_ && (stat_ & StatLycInt) != 0)
            {
                stat_line_ = true;
            }
            UpdateStatLine();
        }
        break;
    }
    case 0xFF41:
        stat_ = static_cast<Byte>(value & StatWritableMask);
        UpdateStatLine();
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
        // While the LCD is off the comparison clock is stopped, so the
        // retained coincidence flag is not updated by LYC writes.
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
    state.stat_line = stat_line_;
    state.first_line_after_enable = first_line_after_enable_;
    state.ly_incremented = ly_incremented_;
    state.selected_sprite_count = static_cast<std::uint32_t>(selected_sprite_count_);
    for (std::size_t i = 0; i < selected_sprites_.size(); ++i)
    {
        state.selected_sprites[i].x = selected_sprites_[i].x;
        state.selected_sprites[i].tile = selected_sprites_[i].tile;
        state.selected_sprites[i].flags = selected_sprites_[i].flags;
        state.selected_sprites[i].row = selected_sprites_[i].row;
        state.selected_sprites[i].oam_index = selected_sprites_[i].oamIndex;
        state.selected_sprites[i].height = selected_sprites_[i].height;
    }
    for (std::size_t i = 0; i < pixel_due_.size(); ++i)
    {
        state.pixel_due[i] = pixel_due_[i];
    }
    state.next_pixel = next_pixel_;
    state.mode3_end = mode3_end_;
    state.render_line = render_line_;
    state.window_shown_this_line = window_shown_this_line_;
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
    stat_line_ = state.stat_line;
    first_line_after_enable_ = state.first_line_after_enable;
    ly_incremented_ = state.ly_incremented;
    selected_sprite_count_ = static_cast<std::size_t>(state.selected_sprite_count);
    for (std::size_t i = 0; i < selected_sprites_.size(); ++i)
    {
        selected_sprites_[i].x = state.selected_sprites[i].x;
        selected_sprites_[i].tile = state.selected_sprites[i].tile;
        selected_sprites_[i].flags = state.selected_sprites[i].flags;
        selected_sprites_[i].row = state.selected_sprites[i].row;
        selected_sprites_[i].oamIndex = state.selected_sprites[i].oam_index;
        selected_sprites_[i].height = state.selected_sprites[i].height;
    }
    for (std::size_t i = 0; i < pixel_due_.size(); ++i)
    {
        pixel_due_[i] = state.pixel_due[i];
    }
    next_pixel_ = state.next_pixel;
    mode3_end_ = state.mode3_end;
    render_line_ = state.render_line;
    window_shown_this_line_ = state.window_shown_this_line;
    framebuffer_ = state.framebuffer;
}
