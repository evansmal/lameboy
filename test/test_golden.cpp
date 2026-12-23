#include "cartridge.hpp"
#include "joypad.hpp"
#include "ppu.hpp"
#include "system.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <print>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace
{

constexpr std::uint64_t kFnvOffsetBasis = 0xcbf29ce484222325ULL;
constexpr std::uint64_t kFnvPrime = 0x00000100000001b3ULL;

std::uint64_t HashFramebuffer(const PPU::Framebuffer &framebuffer)
{
    std::uint64_t hash = kFnvOffsetBasis;
    for (const Byte pixel : framebuffer)
    {
        hash ^= pixel;
        hash *= kFnvPrime;
    }
    return hash;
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

std::uint64_t TetrisTitleHash()
{
    System system(LoadRom("roms/Tetris.gb"));
    system.RunFrames(600);
    return HashFramebuffer(system.GetPPU().GetFramebuffer());
}

std::uint64_t TetrisGameplayHash()
{
    System system(LoadRom("roms/Tetris.gb"));
    system.RunFrames(600);
    TapButton(system, Button::Start);
    system.RunFrames(55);
    TapButton(system, Button::Start);
    system.RunFrames(55);
    TapButton(system, Button::Start);
    system.RunFrames(150);
    return HashFramebuffer(system.GetPPU().GetFramebuffer());
}

std::uint64_t PokemonBlueHash()
{
    System system(LoadRom("roms/Pokemon Blue.gb"));
    system.RunFrames(600);
    return HashFramebuffer(system.GetPPU().GetFramebuffer());
}

struct GoldenCase
{
    std::string_view name;
    std::uint64_t expected_hash;
    std::uint64_t (*compute_hash)();
};

} // namespace

int main()
{
    try
    {
        constexpr std::array<GoldenCase, 3> kCases{{
            {"Tetris title screen (600 frames)", 0xede67e6bbcc17904ULL,
             TetrisTitleHash},
            // Tetris reads DIV as an RNG seed; this hash reflects the DMG
            // post-boot DIV phase (0xAB) instead of a zeroed divider.
            {"Tetris gameplay (600 + Start schedule)", 0x43c66de1d4a5d422ULL,
             TetrisGameplayHash},
            {"Pokemon Blue intro (600 frames)", 0xc1fea6c5d794466dULL, PokemonBlueHash},
        }};

        unsigned failures = 0;
        for (const GoldenCase &test_case : kCases)
        {
            const std::uint64_t actual_hash = test_case.compute_hash();
            std::println("{}: 0x{:016x}", test_case.name, actual_hash);
            if (actual_hash != test_case.expected_hash)
            {
                std::println(stderr, "FAIL: {} expected 0x{:016x}, got 0x{:016x}",
                             test_case.name, test_case.expected_hash, actual_hash);
                ++failures;
            }
        }

        if (failures != 0)
        {
            std::println(stderr, "{} golden check(s) failed", failures);
            return EXIT_FAILURE;
        }
        std::println("All golden checks passed");
        return EXIT_SUCCESS;
    }
    catch (const std::exception &exception)
    {
        std::println(stderr, "Error: {}", exception.what());
        return EXIT_FAILURE;
    }
}
