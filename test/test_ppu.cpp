#include "ppu.hpp"

#include <array>
#include <cstddef>
#include <format>
#include <iostream>

namespace
{
int failures = 0;

constexpr Byte LcdcEnable = 0x80;
constexpr Byte LcdcWindowMap = 0x40;
constexpr Byte LcdcWindowEnable = 0x20;
constexpr Byte LcdcUnsignedTileData = 0x10; // LCDC bit 4: 1 = 0x8000 unsigned
constexpr Byte LcdcSignedTileData = 0x00;   // LCDC bit 4: 0 = 0x8800 signed
constexpr Byte LcdcSprite16 = 0x04;
constexpr Byte LcdcSprites = 0x02;
constexpr Byte LcdcBg = 0x01;

#define CHECK(cond)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            std::cerr << std::format("FAIL {}:{}: {}\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

#define CHECK_EQ(actual, expected)                                                                 \
    do                                                                                             \
    {                                                                                              \
        const auto actualValue_ = (actual);                                                        \
        const auto expectedValue_ = (expected);                                                    \
        if (!(actualValue_ == expectedValue_))                                                     \
        {                                                                                          \
            std::cerr << std::format("FAIL {}:{}: {} = {} expected {}\n", __FILE__, __LINE__,    \
                                     #actual, +actualValue_, +expectedValue_);                     \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

class FakePpuMemory : public PpuMemory
{
public:
    std::array<Byte, 0x2000> vram{};
    std::array<Byte, 0xA0> oam{};
    int vblankInterrupts = 0;
    int lcdStatInterrupts = 0;

    Byte ReadVram(Word address) noexcept override
    {
        return vram[static_cast<std::size_t>(address & 0x1FFF)];
    }

    Byte ReadOam(Word address) noexcept override
    {
        if (address >= 0xFE00 && address <= 0xFE9F)
        {
            return oam[static_cast<std::size_t>(address - 0xFE00)];
        }
        return oam[static_cast<std::size_t>(address % 0xA0)];
    }

    void RequestInterrupt(Interrupt interrupt) noexcept override
    {
        using enum Interrupt;
        switch (interrupt)
        {
        case VBlank:
            ++vblankInterrupts;
            break;
        case LcdStat:
            ++lcdStatInterrupts;
            break;
        default:
            break;
        }
    }

    void SetVram(Word address, Byte value) noexcept
    {
        vram[static_cast<std::size_t>(address & 0x1FFF)] = value;
    }

    void SetOam(unsigned index, Byte y, Byte x, Byte tile, Byte flags) noexcept
    {
        const std::size_t base = static_cast<std::size_t>(index) * 4;
        oam[base + 0] = y;
        oam[base + 1] = x;
        oam[base + 2] = tile;
        oam[base + 3] = flags;
    }
};

[[nodiscard]] Byte Fb(const PPU &ppu, unsigned x, unsigned y) noexcept
{
    return ppu.GetFramebuffer()[static_cast<std::size_t>(y) * PPU::ScreenWidth + x];
}

[[nodiscard]] constexpr Byte PatternColor(unsigned px, unsigned py, unsigned variant = 0) noexcept
{
    return static_cast<Byte>((px + py + variant) & 3u);
}

void WriteTileSolid(FakePpuMemory &mem, Word address, Byte color) noexcept
{
    const Byte lo = (color & 1u) != 0 ? 0xFF : 0x00;
    const Byte hi = (color & 2u) != 0 ? 0xFF : 0x00;
    for (unsigned row = 0; row < 8; ++row)
    {
        mem.SetVram(static_cast<Word>(address + row * 2), lo);
        mem.SetVram(static_cast<Word>(address + row * 2 + 1), hi);
    }
}

void WriteTileRowColors(FakePpuMemory &mem, Word address) noexcept
{
    for (unsigned row = 0; row < 8; ++row)
    {
        const Byte color = static_cast<Byte>(row & 3u);
        const Byte lo = (color & 1u) != 0 ? 0xFF : 0x00;
        const Byte hi = (color & 2u) != 0 ? 0xFF : 0x00;
        mem.SetVram(static_cast<Word>(address + row * 2), lo);
        mem.SetVram(static_cast<Word>(address + row * 2 + 1), hi);
    }
}

void WriteTilePattern(FakePpuMemory &mem, Word address, unsigned variant = 0) noexcept
{
    for (unsigned row = 0; row < 8; ++row)
    {
        Byte lo = 0;
        Byte hi = 0;
        for (unsigned px = 0; px < 8; ++px)
        {
            const Byte color = PatternColor(px, row, variant);
            if ((color & 1u) != 0)
            {
                lo = static_cast<Byte>(lo | (1u << (7u - px)));
            }
            if ((color & 2u) != 0)
            {
                hi = static_cast<Byte>(hi | (1u << (7u - px)));
            }
        }
        mem.SetVram(static_cast<Word>(address + row * 2), lo);
        mem.SetVram(static_cast<Word>(address + row * 2 + 1), hi);
    }
}

void WriteTileAlternating(FakePpuMemory &mem, Word address) noexcept
{
    Byte lo = 0;
    for (unsigned px = 1; px < 8; px += 2)
    {
        lo = static_cast<Byte>(lo | (1u << (7u - px)));
    }
    for (unsigned row = 0; row < 8; ++row)
    {
        mem.SetVram(static_cast<Word>(address + row * 2), lo);
        mem.SetVram(static_cast<Word>(address + row * 2 + 1), 0);
    }
}

void FillMap(FakePpuMemory &mem, Word mapBase, Byte tile) noexcept
{
    for (unsigned i = 0; i < 32 * 32; ++i)
    {
        mem.SetVram(static_cast<Word>(mapBase + i), tile);
    }
}

void TestResetDefaults()
{
    FakePpuMemory mem;
    PPU ppu(mem);
    ppu.Reset();

    CHECK_EQ(ppu.ReadRegister(0xFF40), 0x91);
    // STAT writable bits are zero in the post-boot 0x85 value, mode is 2 and
    // the reset coincidence flag is explicitly false.
    CHECK_EQ(ppu.ReadRegister(0xFF41), 0x82);
    CHECK_EQ(ppu.ReadRegister(0xFF42), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF43), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF44), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF45), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF46), 0xFF);
    CHECK_EQ(ppu.ReadRegister(0xFF47), 0xFC);
    CHECK_EQ(ppu.ReadRegister(0xFF48), 0xFF);
    CHECK_EQ(ppu.ReadRegister(0xFF49), 0xFF);
    CHECK_EQ(ppu.ReadRegister(0xFF4A), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF4B), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF4C), 0xFF);
    ppu.WriteRegister(0xFF4C, 0x12);
    CHECK_EQ(ppu.ReadRegister(0xFF4C), 0xFF);

    CHECK_EQ(ppu.Ly(), 0);
    CHECK_EQ(ppu.Mode(), 2);
    CHECK(ppu.LcdEnabled());
    CHECK_EQ(ppu.Lcdc(), 0x91);
    CHECK(!ppu.FrameComplete());
    CHECK_EQ(mem.vblankInterrupts, 0);
    CHECK_EQ(mem.lcdStatInterrupts, 0);
    for (Byte pixel : ppu.GetFramebuffer())
    {
        CHECK_EQ(pixel, 0);
    }

    // LY is read-only; STAT only stores bits 3-6.
    ppu.WriteRegister(0xFF44, 0x55);
    CHECK_EQ(ppu.Ly(), 0);
    CHECK_EQ(ppu.ReadRegister(0xFF44), 0);
    ppu.WriteRegister(0xFF41, 0xFF);
    CHECK_EQ(ppu.ReadRegister(0xFF41), 0xFA);
    ppu.WriteRegister(0xFF41, 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF41), 0x82);
    ppu.WriteRegister(0xFF42, 0x12);
    ppu.WriteRegister(0xFF43, 0x34);
    ppu.WriteRegister(0xFF45, 0x56);
    ppu.WriteRegister(0xFF47, 0x78);
    ppu.WriteRegister(0xFF48, 0x9A);
    ppu.WriteRegister(0xFF49, 0xBC);
    ppu.WriteRegister(0xFF4A, 0xDE);
    ppu.WriteRegister(0xFF4B, 0xF0);
    CHECK_EQ(ppu.ReadRegister(0xFF42), 0x12);
    CHECK_EQ(ppu.ReadRegister(0xFF43), 0x34);
    CHECK_EQ(ppu.ReadRegister(0xFF45), 0x56);
    CHECK_EQ(ppu.ReadRegister(0xFF47), 0x78);
    CHECK_EQ(ppu.ReadRegister(0xFF48), 0x9A);
    CHECK_EQ(ppu.ReadRegister(0xFF49), 0xBC);
    CHECK_EQ(ppu.ReadRegister(0xFF4A), 0xDE);
    CHECK_EQ(ppu.ReadRegister(0xFF4B), 0xF0);
}

void TestTimingAndVBlank()
{
    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        ppu.Tick(79);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK_EQ(ppu.Ly(), 0);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 3);
        CHECK_EQ(ppu.Ly(), 0);
        ppu.Tick(171);
        CHECK_EQ(ppu.Mode(), 3);
        CHECK_EQ(ppu.Ly(), 0);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 0);
        CHECK_EQ(ppu.Ly(), 0);
        ppu.Tick(203);
        CHECK_EQ(ppu.Mode(), 0);
        // LY advances one M-cycle before the scanline's mode 2 starts.
        CHECK_EQ(ppu.Ly(), 1);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK_EQ(ppu.Ly(), 1);

        ppu.Tick(456 * 20 + 10);
        CHECK_EQ(ppu.Ly(), 21);
        CHECK_EQ(ppu.Mode(), 2);
        ppu.Tick(81);
        CHECK_EQ(ppu.Ly(), 21);
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(161);
        CHECK_EQ(ppu.Ly(), 21);
        CHECK_EQ(ppu.Mode(), 0);
        ppu.Tick(204);
        CHECK_EQ(ppu.Ly(), 22);
        CHECK_EQ(ppu.Mode(), 2);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        ppu.Tick(144 * 456);
        CHECK_EQ(ppu.Ly(), 144);
        CHECK_EQ(ppu.Mode(), 1);
        CHECK(ppu.FrameComplete());
        CHECK_EQ(mem.vblankInterrupts, 1);
        CHECK_EQ(mem.lcdStatInterrupts, 0);

        ppu.Tick(100);
        CHECK_EQ(ppu.Ly(), 144);
        CHECK_EQ(ppu.Mode(), 1);
        CHECK_EQ(mem.vblankInterrupts, 1);
        CHECK(ppu.FrameComplete());

        ppu.ClearFrameComplete();
        CHECK(!ppu.FrameComplete());
        ppu.Tick(10 * 456 - 100);
        CHECK_EQ(ppu.Ly(), 0);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK(!ppu.FrameComplete());
        CHECK_EQ(mem.vblankInterrupts, 1);

        ppu.Tick(144 * 456);
        CHECK_EQ(ppu.Ly(), 144);
        CHECK(ppu.FrameComplete());
        CHECK_EQ(mem.vblankInterrupts, 2);
        ppu.ClearFrameComplete();
        ppu.Tick(10 * 456);
        ppu.Tick(144 * 456);
        CHECK_EQ(ppu.Ly(), 144);
        CHECK(ppu.FrameComplete());
        CHECK_EQ(mem.vblankInterrupts, 3);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        // One Tick call spanning a full frame (154 * 456 = 70224 dots).
        ppu.Tick(70224);
        CHECK_EQ(ppu.Ly(), 0);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK_EQ(mem.vblankInterrupts, 1);
        CHECK(ppu.FrameComplete());
        ppu.Tick(70224);
        CHECK_EQ(ppu.Ly(), 0);
        CHECK_EQ(mem.vblankInterrupts, 2);
        ppu.Tick(144 * 456);
        CHECK_EQ(ppu.Ly(), 144);
        CHECK_EQ(mem.vblankInterrupts, 3);
    }
}

void TestLcdDisableAndReenable()
{
    FakePpuMemory mem;
    PPU ppu(mem);
    ppu.Reset();

    ppu.Tick(456 * 5 + 100);
    CHECK_EQ(ppu.Ly(), 5);
    CHECK_EQ(ppu.Mode(), 3);

    ppu.WriteRegister(0xFF40, LcdcUnsignedTileData | LcdcBg);
    CHECK(!ppu.LcdEnabled());
    CHECK_EQ(ppu.Ly(), 0);
    CHECK_EQ(ppu.Mode(), 0);
    CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x03, 0);

    mem.vblankInterrupts = 0;
    mem.lcdStatInterrupts = 0;
    ppu.Tick(200000);
    CHECK_EQ(ppu.Ly(), 0);
    CHECK_EQ(ppu.Mode(), 0);
    CHECK(!ppu.FrameComplete());
    CHECK_EQ(mem.vblankInterrupts, 0);
    CHECK_EQ(mem.lcdStatInterrupts, 0);

    ppu.WriteRegister(0xFF40, LcdcEnable | LcdcUnsignedTileData | LcdcBg);
    CHECK(ppu.LcdEnabled());
    CHECK_EQ(ppu.Ly(), 0);
    // The first scanline after enabling the LCD starts in mode 0.
    CHECK_EQ(ppu.Mode(), 0);
    ppu.Tick(80);
    CHECK_EQ(ppu.Mode(), 3);
    ppu.Tick(172);
    CHECK_EQ(ppu.Mode(), 0);
    ppu.Tick(204);
    CHECK_EQ(ppu.Ly(), 1);
    CHECK_EQ(ppu.Mode(), 2);
    ppu.Tick(143 * 456);
    CHECK_EQ(ppu.Ly(), 144);
    CHECK_EQ(ppu.Mode(), 1);
    CHECK_EQ(mem.vblankInterrupts, 1);
    CHECK(ppu.FrameComplete());
}

void TestLycCoincidence()
{
    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        // The reset coincidence flag is false even though LY == LYC == 0.
        ppu.WriteRegister(0xFF41, 0x40);
        ppu.WriteRegister(0xFF45, 5);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0);
        CHECK_EQ(mem.lcdStatInterrupts, 0);

        ppu.Tick(456 * 5);
        CHECK_EQ(ppu.Ly(), 5);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0x04);
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        ppu.Tick(200);
        CHECK_EQ(ppu.Ly(), 5);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0x04);
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        ppu.Tick(256);
        CHECK_EQ(ppu.Ly(), 6);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0);
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // Reach line 5 of the following frame.
        ppu.Tick(153 * 456);
        CHECK_EQ(ppu.Ly(), 5);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0x04);
        CHECK_EQ(mem.lcdStatInterrupts, 2);

        // Changing LYC away clears coincidence, changing it to the current line
        // raises a fresh coincidence edge.
        ppu.WriteRegister(0xFF45, 10);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0);
        CHECK_EQ(mem.lcdStatInterrupts, 2);
        ppu.WriteRegister(0xFF45, 5);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0x04);
        CHECK_EQ(mem.lcdStatInterrupts, 3);
        ppu.Tick(100);
        CHECK_EQ(mem.lcdStatInterrupts, 3);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        ppu.WriteRegister(0xFF41, 0x00);
        ppu.WriteRegister(0xFF45, 2);
        ppu.Tick(456 * 2);
        CHECK_EQ(ppu.Ly(), 2);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0x04);
        CHECK_EQ(mem.lcdStatInterrupts, 0);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        ppu.WriteRegister(0xFF41, 0x40);
        ppu.WriteRegister(0xFF45, 0);
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0x04);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(400);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
    }
}

void TestStatModeInterrupts()
{
    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF41, 0x20);
        mem.lcdStatInterrupts = 0;
        ppu.Tick(456);
        CHECK_EQ(ppu.Ly(), 1);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(456);
        CHECK_EQ(ppu.Ly(), 2);
        CHECK_EQ(mem.lcdStatInterrupts, 2);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF41, 0x08);
        mem.lcdStatInterrupts = 0;
        ppu.Tick(251);
        CHECK_EQ(ppu.Mode(), 3);
        CHECK_EQ(mem.lcdStatInterrupts, 0);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 0);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(100);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(104);
        CHECK_EQ(ppu.Ly(), 1);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(252);
        CHECK_EQ(ppu.Mode(), 0);
        CHECK_EQ(mem.lcdStatInterrupts, 2);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF41, 0x10);
        mem.vblankInterrupts = 0;
        mem.lcdStatInterrupts = 0;
        ppu.Tick(144 * 456);
        CHECK_EQ(ppu.Ly(), 144);
        CHECK_EQ(ppu.Mode(), 1);
        CHECK_EQ(mem.vblankInterrupts, 1);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(456);
        CHECK_EQ(ppu.Ly(), 145);
        CHECK_EQ(mem.vblankInterrupts, 1);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(9 * 456);
        CHECK_EQ(ppu.Ly(), 0);
        ppu.Tick(144 * 456);
        CHECK_EQ(ppu.Ly(), 144);
        CHECK_EQ(mem.vblankInterrupts, 2);
        CHECK_EQ(mem.lcdStatInterrupts, 2);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF41, 0x28);
        mem.lcdStatInterrupts = 0;
        ppu.Tick(252);
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(204);
        CHECK_EQ(ppu.Ly(), 1);
        CHECK_EQ(ppu.Mode(), 2);
        // The line remained high across HBlank -> Mode 2 because both sources
        // are enabled, so entering Mode 2 does not raise a second interrupt.
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(456);
        CHECK_EQ(mem.lcdStatInterrupts, 2);
    }
}

void TestBackgroundRendering()
{
    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        ppu.WriteRegister(0xFF47, 0x1B);
        WriteTilePattern(mem, 0x8000);
        FillMap(mem, 0x9800, 0);
        ppu.Tick(456);

        const Byte palette[4] = {3, 2, 1, 0};
        for (unsigned x = 0; x < PPU::ScreenWidth; ++x)
        {
            const Byte color = static_cast<Byte>(x & 3u);
            CHECK_EQ(Fb(ppu, x, 0), palette[color]);
        }
    }

    {
        // LCDC bit 4 = 1: unsigned tile data at 0x8000.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        ppu.WriteRegister(0xFF47, 0xE4);
        WriteTileSolid(mem, 0x8000, 1);
        WriteTileSolid(mem, 0x9000, 2);
        WriteTileSolid(mem, 0x8800, 3);
        WriteTileSolid(mem, 0x8FF0, 1);
        mem.SetVram(0x9800 + 0, 0x00); // 0x00 -> 0x8000
        mem.SetVram(0x9800 + 1, 0x80); // 0x80 -> 0x8800
        mem.SetVram(0x9800 + 2, 0xFF); // 0xFF -> 0x8FF0
        mem.SetVram(0x9800 + 3, 0x01); // 0x01 -> 0x8010 (zeroed VRAM)
        ppu.Tick(456);
        CHECK_EQ(Fb(ppu, 0, 0), 1);
        CHECK_EQ(Fb(ppu, 7, 0), 1);
        CHECK_EQ(Fb(ppu, 8, 0), 3);
        CHECK_EQ(Fb(ppu, 15, 0), 3);
        CHECK_EQ(Fb(ppu, 16, 0), 1);
        CHECK_EQ(Fb(ppu, 23, 0), 1);
        CHECK_EQ(Fb(ppu, 24, 0), 0);
    }

    {
        // LCDC bit 4 = 0: signed tile data based at 0x9000 (tile 0) and
        // extending to 0x8800 for negative indexes.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcSignedTileData);
        ppu.WriteRegister(0xFF47, 0xE4);
        WriteTileSolid(mem, 0x8000, 1);
        WriteTileSolid(mem, 0x9000, 2);
        WriteTileSolid(mem, 0x8800, 3);
        WriteTileSolid(mem, 0x8FF0, 1);
        WriteTileSolid(mem, 0x97F0, 2);
        mem.SetVram(0x9800 + 0, 0x00); // 0x00 -> 0x9000
        mem.SetVram(0x9800 + 1, 0x80); // -128 -> 0x8800
        mem.SetVram(0x9800 + 2, 0xFF); // -1 -> 0x8FF0
        mem.SetVram(0x9800 + 3, 0x01); // +1 -> 0x9010 (zeroed VRAM)
        mem.SetVram(0x9800 + 4, 0x7F); // +127 -> 0x97F0
        ppu.Tick(456);
        CHECK_EQ(Fb(ppu, 0, 0), 2);
        CHECK_EQ(Fb(ppu, 7, 0), 2);
        CHECK_EQ(Fb(ppu, 8, 0), 3);
        CHECK_EQ(Fb(ppu, 15, 0), 3);
        CHECK_EQ(Fb(ppu, 16, 0), 1);
        CHECK_EQ(Fb(ppu, 23, 0), 1);
        CHECK_EQ(Fb(ppu, 24, 0), 0);
        CHECK_EQ(Fb(ppu, 32, 0), 2);
        CHECK_EQ(Fb(ppu, 39, 0), 2);
    }

    {
        // BG/window disabled: always white, even with a palette mapping color 0
        // to a dark shade.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable);
        ppu.WriteRegister(0xFF47, 0xFF);
        WriteTileSolid(mem, 0x8000, 1);
        FillMap(mem, 0x9800, 0);
        ppu.Tick(456);
        for (unsigned x = 0; x < PPU::ScreenWidth; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), 0);
        }
    }
}

void TestBackgroundScrolling()
{
    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        ppu.WriteRegister(0xFF47, 0xE4);
        ppu.WriteRegister(0xFF43, 252); // SCX
        ppu.WriteRegister(0xFF42, 252); // SCY
        for (unsigned tile = 0; tile < 4; ++tile)
        {
            WriteTileSolid(mem, static_cast<Word>(0x8000 + tile * 16), static_cast<Byte>(tile));
        }
        FillMap(mem, 0x9800, 0);
        mem.SetVram(0x9800 + 31 * 32 + 31, 3);
        mem.SetVram(0x9800 + 0 * 32 + 0, 1);
        mem.SetVram(0x9800 + 0 * 32 + 31, 2);
        mem.SetVram(0x9800 + 31 * 32 + 0, 1);

        ppu.Tick(456 * 5);
        CHECK_EQ(ppu.Ly(), 5);

        // Line 0: worldY = 252 (map row 31); worldX wraps at x = 4.
        CHECK_EQ(Fb(ppu, 0, 0), 3);
        CHECK_EQ(Fb(ppu, 3, 0), 3);
        CHECK_EQ(Fb(ppu, 4, 0), 1);
        CHECK_EQ(Fb(ppu, 11, 0), 1);
        CHECK_EQ(Fb(ppu, 12, 0), 0);
        CHECK_EQ(Fb(ppu, 159, 0), 0);

        // Line 4: worldY = 0 (map row 0), worldX still wraps at x = 4.
        CHECK_EQ(Fb(ppu, 0, 4), 2);
        CHECK_EQ(Fb(ppu, 3, 4), 2);
        CHECK_EQ(Fb(ppu, 4, 4), 1);
        CHECK_EQ(Fb(ppu, 11, 4), 1);
        CHECK_EQ(Fb(ppu, 12, 4), 0);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        ppu.WriteRegister(0xFF47, 0xE4);
        ppu.WriteRegister(0xFF43, 5);
        ppu.WriteRegister(0xFF42, 3);
        WriteTilePattern(mem, 0x8000, 0);
        FillMap(mem, 0x9800, 0);
        ppu.Tick(456 * 2);
        for (unsigned x = 0; x < PPU::ScreenWidth; ++x)
        {
            const Byte px = static_cast<Byte>((x + 5) % 8);
            CHECK_EQ(Fb(ppu, x, 0), PatternColor(px, 3, 0));
            CHECK_EQ(Fb(ppu, x, 1), PatternColor(px, 4, 0));
        }
    }
}

void TestWindowRendering()
{
    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcWindowMap | LcdcWindowEnable |
                                       LcdcUnsignedTileData | LcdcBg);
        ppu.WriteRegister(0xFF47, 0xE4);
        WriteTileSolid(mem, 0x8000 + 1 * 16, 1);
        WriteTileRowColors(mem, 0x8000 + 2 * 16);
        FillMap(mem, 0x9800, 1);
        FillMap(mem, 0x9C00, 2);
        ppu.WriteRegister(0xFF4A, 16); // WY
        ppu.WriteRegister(0xFF4B, 17); // WX -> window starts at x = 10

        ppu.Tick(456 * 21);
        CHECK_EQ(ppu.Ly(), 21);

        // Before WY, window is not shown.
        CHECK_EQ(Fb(ppu, 0, 15), 1);
        CHECK_EQ(Fb(ppu, 10, 15), 1);
        // WY line: window starts at x=10 with window row 0 (color 0).
        CHECK_EQ(Fb(ppu, 9, 16), 1);
        CHECK_EQ(Fb(ppu, 10, 16), 0);
        CHECK_EQ(Fb(ppu, 159, 16), 0);
        // Window line counter advances once per rendered line.
        CHECK_EQ(Fb(ppu, 10, 17), 1);
        CHECK_EQ(Fb(ppu, 10, 18), 2);
        CHECK_EQ(Fb(ppu, 10, 19), 3);
        CHECK_EQ(Fb(ppu, 10, 20), 0);
    }

    {
        // WX = 167 disables the window and must not advance the window line
        // counter. Enabling it later starts at window line 0.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcWindowMap | LcdcWindowEnable |
                                       LcdcUnsignedTileData | LcdcBg);
        ppu.WriteRegister(0xFF47, 0xE4);
        WriteTileSolid(mem, 0x8000 + 1 * 16, 1);
        WriteTileRowColors(mem, 0x8000 + 2 * 16);
        FillMap(mem, 0x9800, 1);
        FillMap(mem, 0x9C00, 2);
        ppu.WriteRegister(0xFF4A, 0);
        ppu.WriteRegister(0xFF4B, 167);

        ppu.Tick(456 * 3);
        CHECK_EQ(ppu.Ly(), 3);
        CHECK_EQ(Fb(ppu, 0, 0), 1);
        CHECK_EQ(Fb(ppu, 80, 2), 1);

        ppu.WriteRegister(0xFF4B, 7);
        ppu.Tick(456 * 3);
        CHECK_EQ(ppu.Ly(), 6);
        CHECK_EQ(Fb(ppu, 0, 3), 0);
        CHECK_EQ(Fb(ppu, 159, 3), 0);
        CHECK_EQ(Fb(ppu, 0, 4), 1);
        CHECK_EQ(Fb(ppu, 0, 5), 2);
    }

    {
        // WX = 166 is still enabled: only the last pixel (x = 159) shows
        // window pixel 0, and the window line still advances.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcWindowMap | LcdcWindowEnable |
                                       LcdcUnsignedTileData | LcdcBg);
        ppu.WriteRegister(0xFF47, 0xE4);
        WriteTileSolid(mem, 0x8000 + 1 * 16, 1);
        WriteTileRowColors(mem, 0x8000 + 2 * 16);
        FillMap(mem, 0x9800, 1);
        FillMap(mem, 0x9C00, 2);
        ppu.WriteRegister(0xFF4A, 0);
        ppu.WriteRegister(0xFF4B, 166);

        ppu.Tick(456 * 3);
        CHECK_EQ(Fb(ppu, 158, 0), 1);
        CHECK_EQ(Fb(ppu, 159, 0), 0);
        CHECK_EQ(Fb(ppu, 159, 2), 2);
    }
}

void TestSprites()
{
    {
        // 8x8 sprite, OBP0 mapping, transparency, no flips.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0x1B); // OBP0: c0->3 (unused), c1->2, c2->1, c3->0
        ppu.WriteRegister(0xFF49, 0xE4);
        WriteTilePattern(mem, 0x8000 + 1 * 16, 0);
        mem.SetOam(0, 16, 8 + 10, 1, 0x00);

        ppu.Tick(456);
        const Byte expected[8] = {0, 2, 1, 0, 0, 2, 1, 0};
        for (unsigned px = 0; px < 8; ++px)
        {
            CHECK_EQ(Fb(ppu, 10 + px, 0), expected[px]);
        }
        CHECK_EQ(Fb(ppu, 9, 0), 0);
        CHECK_EQ(Fb(ppu, 18, 0), 0);
    }

    {
        // OBP1 selection and transparent color 0 not being drawn even when the
        // palette maps color 0 to shade 3.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        ppu.WriteRegister(0xFF49, 0xFF);
        WriteTilePattern(mem, 0x8000 + 1 * 16, 0);
        mem.SetOam(0, 16, 8, 1, 0x10);

        ppu.Tick(456);
        for (unsigned px = 0; px < 8; ++px)
        {
            const Byte color = PatternColor(px, 0, 0);
            CHECK_EQ(Fb(ppu, px, 0), color == 0 ? 0 : 3);
        }
    }

    {
        // X and Y flips.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        WriteTilePattern(mem, 0x8000 + 1 * 16, 0);
        mem.SetOam(0, 16, 8 + 10, 1, 0x20);

        ppu.Tick(456);
        for (unsigned px = 0; px < 8; ++px)
        {
            CHECK_EQ(Fb(ppu, 10 + px, 0), PatternColor(7 - px, 0, 0));
        }

        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        mem.SetOam(0, 16, 8 + 10, 1, 0x40);
        ppu.Tick(456);
        for (unsigned px = 0; px < 8; ++px)
        {
            CHECK_EQ(Fb(ppu, 10 + px, 0), PatternColor(px, 7, 0));
        }

        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        mem.SetOam(0, 16, 8 + 10, 1, 0x60);
        ppu.Tick(456);
        for (unsigned px = 0; px < 8; ++px)
        {
            CHECK_EQ(Fb(ppu, 10 + px, 0), PatternColor(7 - px, 7, 0));
        }
    }

    {
        // 8x16 sprites: odd tile index 3 uses tiles 2 (top) and 3 (bottom).
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites | LcdcSprite16);
        ppu.WriteRegister(0xFF48, 0xE4);
        WriteTilePattern(mem, 0x8000 + 2 * 16, 1);
        WriteTilePattern(mem, 0x8000 + 3 * 16, 2);
        mem.SetOam(0, 16, 8 + 10, 3, 0x00);

        ppu.Tick(456 * 16);
        for (unsigned px = 0; px < 8; ++px)
        {
            CHECK_EQ(Fb(ppu, 10 + px, 0), PatternColor(px, 0, 1));
            CHECK_EQ(Fb(ppu, 10 + px, 7), PatternColor(px, 7, 1));
            CHECK_EQ(Fb(ppu, 10 + px, 8), PatternColor(px, 0, 2));
            CHECK_EQ(Fb(ppu, 10 + px, 15), PatternColor(px, 7, 2));
        }
        CHECK_EQ(Fb(ppu, 9, 0), 0);
        CHECK_EQ(Fb(ppu, 18, 0), 0);
    }

    {
        // 8x16 Y flip swaps halves and rows.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites | LcdcSprite16);
        ppu.WriteRegister(0xFF48, 0xE4);
        WriteTilePattern(mem, 0x8000 + 2 * 16, 1);
        WriteTilePattern(mem, 0x8000 + 3 * 16, 2);
        mem.SetOam(0, 16, 8 + 10, 3, 0x40);

        ppu.Tick(456 * 16);
        for (unsigned px = 0; px < 8; ++px)
        {
            // Line 0 becomes row 15: bottom tile, row 7.
            CHECK_EQ(Fb(ppu, 10 + px, 0), PatternColor(px, 7, 2));
            // Line 8 becomes row 7: top tile, row 7.
            CHECK_EQ(Fb(ppu, 10 + px, 8), PatternColor(px, 7, 1));
            // Line 15 becomes row 0: top tile, row 0.
            CHECK_EQ(Fb(ppu, 10 + px, 15), PatternColor(px, 0, 1));
        }
    }

    {
        // X priority: smaller X wins even if it appears later in OAM.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        WriteTileSolid(mem, 0x8000 + 4 * 16, 1);
        WriteTileSolid(mem, 0x8000 + 5 * 16, 2);
        mem.SetOam(0, 16, 8 + 12, 5, 0x00);
        mem.SetOam(1, 16, 8 + 10, 4, 0x00);

        ppu.Tick(456);
        CHECK_EQ(Fb(ppu, 9, 0), 0);
        CHECK_EQ(Fb(ppu, 10, 0), 1);
        CHECK_EQ(Fb(ppu, 12, 0), 1);
        CHECK_EQ(Fb(ppu, 17, 0), 1);
        CHECK_EQ(Fb(ppu, 18, 0), 2);
        CHECK_EQ(Fb(ppu, 19, 0), 2);
        CHECK_EQ(Fb(ppu, 20, 0), 0);

        // Equal X: lower OAM index wins.
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        mem.SetOam(0, 16, 8 + 20, 4, 0x00);
        mem.SetOam(1, 16, 8 + 20, 5, 0x00);
        ppu.Tick(456);
        CHECK_EQ(Fb(ppu, 19, 0), 0);
        CHECK_EQ(Fb(ppu, 20, 0), 1);
        CHECK_EQ(Fb(ppu, 27, 0), 1);
        CHECK_EQ(Fb(ppu, 28, 0), 0);
    }

    {
        // Only the first 10 matching sprites on a scanline are rendered.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        WriteTileSolid(mem, 0x8000 + 4 * 16, 1);
        for (unsigned i = 0; i < 11; ++i)
        {
            mem.SetOam(i, 16, static_cast<Byte>(8 + i * 8), 4, 0x00);
        }

        ppu.Tick(456);
        for (unsigned x = 0; x < 80; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), 1);
        }
        for (unsigned x = 80; x < 88; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), 0);
        }
    }

    {
        // Behind-BG priority: hidden where BG color != 0, visible over BG color 0.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites | LcdcBg | LcdcUnsignedTileData);
        ppu.WriteRegister(0xFF47, 0xE4);
        ppu.WriteRegister(0xFF48, 0xE4);
        WriteTileAlternating(mem, 0x8000);
        WriteTileSolid(mem, 0x8000 + 4 * 16, 2);
        FillMap(mem, 0x9800, 0);
        mem.SetOam(0, 16, 8, 4, 0x80);

        ppu.Tick(456);
        for (unsigned px = 0; px < 8; ++px)
        {
            CHECK_EQ(Fb(ppu, px, 0), (px & 1u) == 0 ? 2 : 1);
        }

        // Without the behind-BG flag the sprite covers all 8 BG pixels.
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites | LcdcBg | LcdcUnsignedTileData);
        ppu.WriteRegister(0xFF47, 0xE4);
        ppu.WriteRegister(0xFF48, 0xE4);
        mem.SetOam(0, 16, 8, 4, 0x00);
        ppu.Tick(456);
        for (unsigned px = 0; px < 8; ++px)
        {
            CHECK_EQ(Fb(ppu, px, 0), 2);
        }

        // With BG disabled, BG color is 0 so a behind-BG sprite is visible.
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        mem.SetOam(0, 16, 8, 4, 0x80);
        ppu.Tick(456);
        for (unsigned px = 0; px < 8; ++px)
        {
            CHECK_EQ(Fb(ppu, px, 0), 2);
        }
    }

    {
        // Off-screen clipping horizontally and special Y=0 hiding.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        WriteTileSolid(mem, 0x8000 + 4 * 16, 1);
        mem.SetOam(0, 16, 4, 4, 0x00);   // screen x = -4
        mem.SetOam(1, 16, 166, 4, 0x00); // screen x = 158
        mem.SetOam(2, 0, 58, 4, 0x00);   // Y = 0 hides sprite

        ppu.Tick(456);
        CHECK_EQ(Fb(ppu, 0, 0), 1);
        CHECK_EQ(Fb(ppu, 3, 0), 1);
        CHECK_EQ(Fb(ppu, 4, 0), 0);
        CHECK_EQ(Fb(ppu, 50, 0), 0);
        CHECK_EQ(Fb(ppu, 57, 0), 0);
        CHECK_EQ(Fb(ppu, 157, 0), 0);
        CHECK_EQ(Fb(ppu, 158, 0), 1);
        CHECK_EQ(Fb(ppu, 159, 0), 1);
    }
}
void TestStatBlockingAndEdges()
{
    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        // HBlank interrupt while in Mode 2: inactive, no edge.
        ppu.WriteRegister(0xFF41, 0x08);
        CHECK(!ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 0);

        // Enabling the Mode 2 OAM source while in Mode 2 raises the line once.
        ppu.WriteRegister(0xFF41, 0x28);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // Rewriting STAT while the line is already high does not retrigger,
        // even when another currently-satisfied source is enabled.
        ppu.WriteRegister(0xFF41, 0x28);
        ppu.WriteRegister(0xFF41, 0x38);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // Dropping the line and raising it again produces a fresh edge.
        ppu.WriteRegister(0xFF41, 0x00);
        CHECK(!ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.WriteRegister(0xFF41, 0x20);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 2);

        ppu.Tick(80);
        CHECK_EQ(ppu.Mode(), 3);
        CHECK(!ppu.StatLine());
        ppu.Tick(172);
        CHECK_EQ(ppu.Mode(), 0);
        CHECK(!ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 2);
        ppu.Tick(204);
        CHECK_EQ(ppu.Ly(), 1);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 3);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        // HBlank raises the line; enabling LYC for the current line while the
        // line is already high must be blocked from generating another edge.
        ppu.WriteRegister(0xFF45, 0);
        ppu.WriteRegister(0xFF41, 0x08);
        ppu.Tick(252);
        CHECK_EQ(ppu.Mode(), 0);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        ppu.WriteRegister(0xFF41, 0x48); // Add LYC (LY == LYC == 0).
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // Removing HBlank keeps the line high via LYC: still no new edge.
        ppu.WriteRegister(0xFF41, 0x40);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        ppu.WriteRegister(0xFF41, 0x00);
        CHECK(!ppu.StatLine());
        ppu.WriteRegister(0xFF41, 0x40);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 2);

        // Mid-line LYC changes recompute coincidence and the STAT line.
        ppu.WriteRegister(0xFF45, 5);
        CHECK(!ppu.StatLine());
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0);
        ppu.WriteRegister(0xFF45, 0);
        CHECK(ppu.StatLine());
        CHECK_EQ(ppu.ReadRegister(0xFF41) & 0x04, 0x04);
        CHECK_EQ(mem.lcdStatInterrupts, 3);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();

        ppu.WriteRegister(0xFF41, 0x20); // Mode 2 source active immediately.
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // Disabling the LCD forces the line low without interrupting.
        ppu.WriteRegister(0xFF40, 0x00);
        CHECK(!ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // STAT writes while the LCD is off never request an interrupt.
        ppu.WriteRegister(0xFF41, 0x78);
        ppu.WriteRegister(0xFF41, 0x20);
        CHECK(!ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // Re-enabling the LCD starts in mode 0 for the first scanline, so the
        // mode 2 source stays inactive until the next line begins.
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        CHECK(!ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);
        ppu.Tick(456);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 2);
    }

    {
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF41, 0x40);

        // Establish LY == LYC coincidence while the LCD is on.
        ppu.Tick(1);
        CHECK((ppu.ReadRegister(0xFF41) & 0x04) == 0x04);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // The coincidence flag is retained while off, and LYC writes have no
        // effect because the comparison clock is stopped.
        ppu.WriteRegister(0xFF40, 0x00);
        CHECK((ppu.ReadRegister(0xFF41) & 0x04) == 0x04);
        CHECK(!ppu.StatLine());
        ppu.WriteRegister(0xFF45, 1);
        CHECK((ppu.ReadRegister(0xFF41) & 0x04) == 0x04);
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // Re-enabling compares LY=0 with LYC=1: flag clears, no interrupt.
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        CHECK((ppu.ReadRegister(0xFF41) & 0x04) == 0);
        CHECK(!ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 1);

        // Flag false -> true on re-enable generates an interrupt.
        ppu.WriteRegister(0xFF45, 0);
        CHECK_EQ(mem.lcdStatInterrupts, 2);
        CHECK(ppu.StatLine());

        // Flag true -> true across an off/on cycle is blocked from retriggering.
        ppu.WriteRegister(0xFF40, 0x00);
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        CHECK((ppu.ReadRegister(0xFF41) & 0x04) == 0x04);
        CHECK(ppu.StatLine());
        CHECK_EQ(mem.lcdStatInterrupts, 2);
    }
}

void TestVariableMode3Duration()
{
    {
        // SCX fine offset adds 0..7 dots to the 172-dot base mode 3.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        ppu.WriteRegister(0xFF43, 5);

        ppu.Tick(80);
        CHECK_EQ(ppu.Mode(), 3);
        CHECK_EQ(ppu.Ly(), 0);
        ppu.Tick(176);
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 0);
        CHECK_EQ(ppu.Ly(), 0);

        // Total line length stays 456 dots; LY advances 4 dots early.
        ppu.Tick(198);
        CHECK_EQ(ppu.Mode(), 0);
        CHECK_EQ(ppu.Ly(), 1);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK_EQ(ppu.Ly(), 1);
    }

    {
        // Only the low 3 bits of SCX contribute to mode 3 length.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        ppu.WriteRegister(0xFF43, 0xF8);

        ppu.Tick(80);
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(171);
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 0);
        ppu.Tick(204);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK_EQ(ppu.Ly(), 1);
    }

    {
        // An on-screen sprite incurs a 6-dot fetch penalty plus the BG fetch
        // wait for its tile (5 dots for an aligned tile), less the 3-dot DMG
        // phase adjustment: 172 + (6 + 5 - 3) = 180 dots.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        mem.SetOam(0, 16, 8, 1, 0);

        ppu.Tick(80);
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(179); // 172 + 8 = 180
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 0);
        ppu.Tick(456 - 80 - 180);
        CHECK_EQ(ppu.Mode(), 2);
        CHECK_EQ(ppu.Ly(), 1);

        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        mem.SetOam(0, 16, 8, 1, 0);
        mem.SetOam(1, 16, 16, 1, 0);
        mem.SetOam(2, 16, 24, 1, 0);

        ppu.Tick(80);
        CHECK_EQ(ppu.Mode(), 3);
        // Three separate tiles each add 8 dots: 172 + 30 = 202 dots.
        ppu.Tick(201);
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 0);
    }

    {
        // Sprites disabled in LCDC do not add a mode 3 penalty.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
        mem.SetOam(0, 16, 8, 1, 0);

        ppu.Tick(80);
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(171);
        CHECK_EQ(ppu.Mode(), 3);
        ppu.Tick(1);
        CHECK_EQ(ppu.Mode(), 0);
    }
}

void SetupPatternBackground(FakePpuMemory &mem, PPU &ppu) noexcept
{
    ppu.Reset();
    ppu.WriteRegister(0xFF40, LcdcEnable | LcdcBg | LcdcUnsignedTileData);
    ppu.WriteRegister(0xFF47, 0xE4); // Identity palette: color -> shade.
    WriteTilePattern(mem, 0x8000, 0);
    FillMap(mem, 0x9800, 0);
}

void TestMidScanlineBackgroundChanges()
{
    {
        // Changing SCX mid-mode-3 affects only pixels rendered afterwards.
        FakePpuMemory mem;
        PPU ppu(mem);
        SetupPatternBackground(mem, ppu);
        ppu.WriteRegister(0xFF43, 0);

        ppu.Tick(80); // Enter mode 3.
        ppu.Tick(92); // Render pixels 0..80 with SCX=0.
        CHECK_EQ(ppu.Mode(), 3);
        ppu.WriteRegister(0xFF43, 1);
        ppu.Tick(456 - 80 - 92);

        for (unsigned x = 0; x <= 80; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), PatternColor(x % 8, 0, 0));
        }
        for (unsigned x = 81; x < PPU::ScreenWidth; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), PatternColor((x + 1) % 8, 0, 0));
        }
    }

    {
        // Changing SCY mid-mode-3 changes the source row for later pixels.
        FakePpuMemory mem;
        PPU ppu(mem);
        SetupPatternBackground(mem, ppu);
        ppu.WriteRegister(0xFF42, 0);

        ppu.Tick(80);
        ppu.Tick(92);
        ppu.WriteRegister(0xFF42, 3);
        ppu.Tick(456 - 80 - 92);

        for (unsigned x = 0; x <= 80; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), PatternColor(x % 8, 0, 0));
        }
        for (unsigned x = 81; x < PPU::ScreenWidth; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), PatternColor(x % 8, 3, 0));
        }
    }

    {
        // Disabling LCDC bit 0 (BG enable) mid-line blanks later pixels.
        FakePpuMemory mem;
        PPU ppu(mem);
        SetupPatternBackground(mem, ppu);

        ppu.Tick(80);
        ppu.Tick(52); // Pixels 0..40 rendered.
        CHECK_EQ(Fb(ppu, 1, 0), 1);
        CHECK_EQ(Fb(ppu, 39, 0), 3);
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcUnsignedTileData);
        ppu.Tick(456 - 80 - 52);

        for (unsigned x = 41; x < PPU::ScreenWidth; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), 0);
        }
    }

    {
        // Changing BGP mid-line remaps all subsequent background pixels.
        FakePpuMemory mem;
        PPU ppu(mem);
        SetupPatternBackground(mem, ppu);

        ppu.Tick(80);
        ppu.Tick(52);
        ppu.WriteRegister(0xFF47, 0x1B);
        ppu.Tick(456 - 80 - 52);

        for (unsigned x = 0; x <= 40; ++x)
        {
            CHECK_EQ(Fb(ppu, x, 0), PatternColor(x % 8, 0, 0));
        }
        for (unsigned x = 41; x < PPU::ScreenWidth; ++x)
        {
            const Byte raw = PatternColor(x % 8, 0, 0);
            const Byte expected = static_cast<Byte>((0x1Bu >> (raw * 2u)) & 3u);
            CHECK_EQ(Fb(ppu, x, 0), expected);
        }
    }
}

void TestMidScanlineSpriteAndWindowChanges()
{
    {
        // Changing OBP0 mid-line affects subsequent pixels of a sprite.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcSprites);
        ppu.WriteRegister(0xFF48, 0xE4);
        WriteTilePattern(mem, 0x8000 + 1 * 16, 0);
        mem.SetOam(0, 16, 8 + 40, 1, 0x00);

        ppu.Tick(80);
        ppu.Tick(60); // Renders through x = 42 (pixels x40..42 use OBP0=0xE4).
        CHECK_EQ(Fb(ppu, 41, 0), 1);
        CHECK_EQ(Fb(ppu, 42, 0), 2);
        ppu.WriteRegister(0xFF48, 0x1B);
        ppu.Tick(456 - 80 - 60);

        CHECK_EQ(Fb(ppu, 41, 0), 1);
        CHECK_EQ(Fb(ppu, 42, 0), 2);
        CHECK_EQ(Fb(ppu, 43, 0), 0); // Raw color 3 -> shade 0, or transparent x44.
        CHECK_EQ(Fb(ppu, 44, 0), 0);
        CHECK_EQ(Fb(ppu, 45, 0), 2); // Raw color 1 remapped to shade 2.
        CHECK_EQ(Fb(ppu, 46, 0), 1); // Raw color 2 remapped to shade 1.
        CHECK_EQ(Fb(ppu, 47, 0), 0);
        CHECK_EQ(Fb(ppu, 48, 0), 0);
    }

    {
        // Enabling the window with a mid-line WX write affects later pixels.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcWindowMap | LcdcWindowEnable |
                                       LcdcUnsignedTileData | LcdcBg);
        ppu.WriteRegister(0xFF47, 0xE4);
        WriteTileSolid(mem, 0x8000 + 1 * 16, 1);
        WriteTileSolid(mem, 0x8000 + 2 * 16, 2);
        FillMap(mem, 0x9800, 1);
        FillMap(mem, 0x9C00, 2);
        ppu.WriteRegister(0xFF4A, 0);   // WY = 0
        ppu.WriteRegister(0xFF4B, 167); // WX = 167: window disabled.

        ppu.Tick(80);
        ppu.Tick(52); // Pixels 0..40 rendered as background.
        CHECK_EQ(Fb(ppu, 40, 0), 1);
        ppu.WriteRegister(0xFF4B, 50); // Window starts at x = 43.
        ppu.Tick(456 - 80 - 52);

        CHECK_EQ(Fb(ppu, 41, 0), 1);
        CHECK_EQ(Fb(ppu, 42, 0), 1);
        CHECK_EQ(Fb(ppu, 43, 0), 2);
        CHECK_EQ(Fb(ppu, 159, 0), 2);
    }

    {
        // Changing WY mid-line enables the window on the current line.
        FakePpuMemory mem;
        PPU ppu(mem);
        ppu.Reset();
        ppu.WriteRegister(0xFF40, LcdcEnable | LcdcWindowMap | LcdcWindowEnable |
                                       LcdcUnsignedTileData | LcdcBg);
        ppu.WriteRegister(0xFF47, 0xE4);
        WriteTileSolid(mem, 0x8000 + 1 * 16, 1);
        WriteTileSolid(mem, 0x8000 + 2 * 16, 2);
        FillMap(mem, 0x9800, 1);
        FillMap(mem, 0x9C00, 2);
        ppu.WriteRegister(0xFF4A, 1); // WY = 1: no window on line 0.
        ppu.WriteRegister(0xFF4B, 7); // WX = 7: window starts at x = 0.

        ppu.Tick(80);
        ppu.Tick(52);
        CHECK_EQ(Fb(ppu, 40, 0), 1);
        ppu.WriteRegister(0xFF4A, 0);
        ppu.Tick(456 - 80 - 52);

        CHECK_EQ(Fb(ppu, 40, 0), 1);
        CHECK_EQ(Fb(ppu, 41, 0), 2);
        CHECK_EQ(Fb(ppu, 159, 0), 2);
    }
}
} // namespace

int main()
{
    TestResetDefaults();
    TestTimingAndVBlank();
    TestLcdDisableAndReenable();
    TestLycCoincidence();
    TestStatModeInterrupts();
    TestStatBlockingAndEdges();
    TestBackgroundRendering();
    TestBackgroundScrolling();
    TestWindowRendering();
    TestSprites();
    TestVariableMode3Duration();
    TestMidScanlineBackgroundChanges();
    TestMidScanlineSpriteAndWindowChanges();

    if (failures != 0)
    {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All PPU tests passed\n";
    return 0;
}
