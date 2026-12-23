#include "cartridge.hpp"
#include "joypad.hpp"
#include "ppu.hpp"
#include "system.hpp"

#include <array>
#include <cstdlib>
#include <format>
#include <print>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace
{

int g_failures = 0;

void Check(bool condition, std::string_view message)
{
    if (!condition)
    {
        std::println(stderr, "FAIL: {}", message);
        ++g_failures;
    }
}

struct ShadeStats
{
    std::array<unsigned, 4> counts{};
    unsigned distinct = 0;
    unsigned non_white = 0;
};

ShadeStats AnalyzeFramebuffer(const PPU::Framebuffer &framebuffer)
{
    ShadeStats stats;
    for (const Byte pixel : framebuffer)
    {
        ++stats.counts[pixel & 0x3];
    }
    for (std::size_t i = 0; i < stats.counts.size(); ++i)
    {
        if (stats.counts[i] > 0)
        {
            ++stats.distinct;
        }
        if (i != 0)
        {
            stats.non_white += stats.counts[i];
        }
    }
    return stats;
}

Cartridge LoadRom(std::string_view path)
{
    auto cartridge = Cartridge::Load(path);
    if (!cartridge)
    {
        throw std::runtime_error(cartridge.error());
    }
    return std::move(*cartridge);
}

void TapButton(System &system, Button button, unsigned hold_frames = 5)
{
    Joypad &joypad = system.GetBus().GetJoypad();
    joypad.SetButton(button, true);
    system.RunFrames(hold_frames);
    joypad.SetButton(button, false);
}

void TestTetrisBootsAndPlays()
{
    System system(LoadRom("roms/Tetris.gb"));
    system.RunFrames(600);

    const PPU &ppu = system.GetPPU();
    Check(ppu.LcdEnabled(), "Tetris should leave the LCD enabled");
    Check(ppu.Ly() >= PPU::ScreenHeight && ppu.Ly() < 154,
          "Tetris frame should finish at the start of VBlank");

    const PPU::Framebuffer title = ppu.GetFramebuffer();
    const ShadeStats title_stats = AnalyzeFramebuffer(title);
    std::println("Tetris title shades: {} {} {} {}", title_stats.counts[0], title_stats.counts[1],
                 title_stats.counts[2], title_stats.counts[3]);
    Check(title_stats.distinct >= 3, "Tetris title screen should use multiple shades");
    Check(title_stats.non_white > 5000, "Tetris title screen should render visible content");

    // Title -> options screen.
    TapButton(system, Button::Start);
    system.RunFrames(55);
    const PPU::Framebuffer menu = ppu.GetFramebuffer();
    Check(menu != title, "Start on the Tetris title screen should open the options menu");

    // Options -> level select.
    TapButton(system, Button::Start);
    system.RunFrames(55);
    const PPU::Framebuffer level_select = ppu.GetFramebuffer();
    Check(level_select != menu, "Start on the options menu should open level select");

    // Level select -> gameplay.
    TapButton(system, Button::Start);
    system.RunFrames(150);
    const PPU::Framebuffer gameplay = ppu.GetFramebuffer();
    const ShadeStats gameplay_stats = AnalyzeFramebuffer(gameplay);
    std::println("Tetris gameplay shades: {} {} {} {}", gameplay_stats.counts[0],
                 gameplay_stats.counts[1], gameplay_stats.counts[2], gameplay_stats.counts[3]);
    Check(gameplay != level_select, "Start on level select should begin gameplay");
    Check(gameplay_stats.distinct >= 3, "Tetris gameplay should use multiple shades");
    Check(gameplay_stats.non_white > 2000, "Tetris gameplay should render the board");

    // The next-piece preview is drawn with sprites in OAM slots 8..11.
    unsigned next_piece_pixels = 0;
    for (unsigned y = 112; y < 128; ++y)
    {
        for (unsigned x = 120; x < 144; ++x)
        {
            if (gameplay[y * PPU::ScreenWidth + x] != 0)
            {
                ++next_piece_pixels;
            }
        }
    }
    Check(next_piece_pixels > 0, "Tetris next-piece preview sprites should be rendered");
}

void TestOamAddressing()
{
    System system(LoadRom("roms/Tetris.gb"));
    Bus &bus = system.GetBus();

    // CPU OAM access is blocked in PPU mode 2/3, so disable the LCD first to
    // exercise the OAM address decoding directly.
    bus.Write(0xFF40, 0x00);

    constexpr std::size_t kOamSize = 0xA0;
    std::array<Byte, kOamSize> expected{};
    for (std::size_t i = 0; i < kOamSize; ++i)
    {
        const Byte value = static_cast<Byte>((i * 37u + 11u) & 0xFFu);
        expected[i] = value;
        bus.Write(static_cast<Word>(0xFE00u + i), value);
    }
    for (std::size_t i = 0; i < kOamSize; ++i)
    {
        const Byte via_full_address = bus.ReadOam(static_cast<Word>(0xFE00u + i));
        const Byte via_offset = bus.ReadOam(static_cast<Word>(i));
        Check(via_full_address == expected[i],
              std::format("OAM read at 0x{:04X} should return byte {}", 0xFE00u + i, i));
        Check(via_offset == expected[i],
              std::format("OAM offset read at {} should return the same byte", i));
    }
    Check(bus.ReadOam(0xFEA0) == 0xFF, "OAM read past 0xFE9F should return 0xFF");
}

void TestPokemonBlueBoots()
{
    System system(LoadRom("roms/Pokemon Blue.gb"));
    system.RunFrames(600);

    const PPU &ppu = system.GetPPU();
    const ShadeStats stats = AnalyzeFramebuffer(ppu.GetFramebuffer());
    std::println("Pokemon Blue shades: {} {} {} {}", stats.counts[0], stats.counts[1],
                 stats.counts[2], stats.counts[3]);
    Check(ppu.LcdEnabled(), "Pokemon Blue should leave the LCD enabled");
    Check(stats.distinct >= 3, "Pokemon Blue should render its intro screen");
    Check(stats.non_white > 500, "Pokemon Blue should render visible content");
    Check(system.GetCPU().registers.pc != 0, "Pokemon Blue should be executing code");
}

} // namespace

int main()
{
    TestTetrisBootsAndPlays();
    TestPokemonBlueBoots();
    TestOamAddressing();

    if (g_failures != 0)
    {
        std::println(stderr, "{} integration check(s) failed", g_failures);
        return EXIT_FAILURE;
    }
    std::println("All integration checks passed");
    return EXIT_SUCCESS;
}
