#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <print>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "bootrom.hpp"
#include "cartridge.hpp"
#include "cpu.hpp"
#include "decoder.hpp"
#include "joypad.hpp"
#include "ppu.hpp"
#include "print.h"
#include "system.hpp"
#include "terminal.hpp"
#include "types.hpp"

namespace
{

constexpr std::string_view kUsage = R"(Usage: lameboy <rom_filepath> [options]
  --boot-rom FILE     Load a 256-byte DMG boot ROM and start from 0x0000
  --frames N          Run N frames (default: 600)
  --dump FILE         Write the final framebuffer as a PPM image
  --trace             Print decoded instructions as they execute
  --serial            Print bytes written to the serial port
  --interactive       Play in the terminal at ~60fps (q to quit)
  --press FRAME:BTN   Press a button for 5 frames (btn: a, b, start,
                      select, up, down, left, right)
  --help              Show this message
)";

struct PressEvent
{
    unsigned frame;
    Button button;
};

struct Options
{
    std::string rom_path;
    std::optional<std::string> boot_rom_path;
    unsigned frames = 600;
    std::optional<std::string> dump_path;
    bool trace = false;
    bool show_serial = false;
    bool interactive = false;
    bool show_help = false;
    std::vector<PressEvent> presses;
};

void PrintUsage()
{
    std::print("{}", kUsage);
}

[[nodiscard]] std::optional<unsigned> ParseUnsigned(std::string_view text)
{
    unsigned value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size())
    {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::optional<Button> ParseButton(std::string_view name)
{
    constexpr std::array<std::pair<std::string_view, Button>, 8> kButtons{{
        {"right", Button::Right},
        {"left", Button::Left},
        {"up", Button::Up},
        {"down", Button::Down},
        {"a", Button::A},
        {"b", Button::B},
        {"select", Button::Select},
        {"start", Button::Start},
    }};

    std::string lower;
    lower.reserve(name.size());
    std::ranges::transform(name, std::back_inserter(lower),
                           [](unsigned char character) { return static_cast<char>(std::tolower(character)); });

    for (const auto &[button_name, button] : kButtons)
    {
        if (lower == button_name)
        {
            return button;
        }
    }
    return std::nullopt;
}

bool ParseArgs(int argc, char **argv, Options &options)
{
    if (argc < 2)
    {
        PrintUsage();
        return false;
    }

    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h")
        {
            options.show_help = true;
            return true;
        }
        if (arg == "--boot-rom")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--boot-rom requires a path");
                return false;
            }
            options.boot_rom_path = argv[++i];
        }
        else if (arg == "--frames")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--frames requires a value");
                return false;
            }
            const auto frames = ParseUnsigned(argv[++i]);
            if (!frames)
            {
                std::println(stderr, "Invalid frame count: {}", argv[i]);
                return false;
            }
            options.frames = *frames;
        }
        else if (arg == "--dump")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--dump requires a path");
                return false;
            }
            options.dump_path = argv[++i];
        }
        else if (arg == "--trace")
        {
            options.trace = true;
        }
        else if (arg == "--serial")
        {
            options.show_serial = true;
        }
        else if (arg == "--interactive" || arg == "-i")
        {
            options.interactive = true;
        }
        else if (arg == "--press")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--press requires FRAME:BTN");
                return false;
            }
            const std::string_view spec = argv[++i];
            const auto colon = spec.find(':');
            if (colon == std::string_view::npos)
            {
                std::println(stderr, "Invalid --press value: {}", spec);
                return false;
            }
            const auto frame = ParseUnsigned(spec.substr(0, colon));
            const auto button = ParseButton(spec.substr(colon + 1));
            if (!frame || !button)
            {
                std::println(stderr, "Invalid --press value: {}", spec);
                return false;
            }
            options.presses.push_back(PressEvent{*frame, *button});
        }
        else if (!arg.empty() && arg.front() == '-')
        {
            std::println(stderr, "Unknown option: {}", arg);
            return false;
        }
        else if (options.rom_path.empty())
        {
            options.rom_path = arg;
        }
        else
        {
            std::println(stderr, "Unexpected argument: {}", arg);
            return false;
        }
    }

    if (options.rom_path.empty())
    {
        std::println(stderr, "Expected path to ROM.");
        PrintUsage();
        return false;
    }
    return true;
}

void WritePpm(const std::filesystem::path &path, const PPU::Framebuffer &framebuffer)
{
    std::ofstream out(path, std::ios::binary);
    if (!out)
    {
        throw std::runtime_error(std::format("Could not open {} for writing", path.string()));
    }

    out << "P6\n" << PPU::ScreenWidth << ' ' << PPU::ScreenHeight << "\n255\n";

    constexpr std::array<Byte, 4> kPalette{255, 170, 85, 0};
    std::string buffer;
    buffer.reserve(framebuffer.size() * 3);
    for (const Byte pixel : framebuffer)
    {
        const char shade = static_cast<char>(kPalette[pixel & 0x3]);
        buffer.append(3, shade);
    }
    out.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
}

[[nodiscard]] Button KeyToButton(Key key) noexcept
{
    switch (key)
    {
    case Key::Up:
        return Button::Up;
    case Key::Down:
        return Button::Down;
    case Key::Left:
        return Button::Left;
    case Key::Right:
        return Button::Right;
    case Key::A:
        return Button::A;
    case Key::B:
        return Button::B;
    case Key::Start:
        return Button::Start;
    case Key::Select:
        return Button::Select;
    case Key::Quit:
        break;
    }
    return Button::A;
}

void RunInteractive(System &system)
{
    Terminal terminal;
    terminal.Enter();

    Joypad &joypad = system.GetBus().GetJoypad();
    std::array<int, 8> release_frame{};
    release_frame.fill(-1);

    constexpr int kHoldFrames = 6;
    int frame = 0;
    auto next_frame = std::chrono::steady_clock::now();
    bool running = true;

    while (running)
    {
        for (const Key key : terminal.PollKeys())
        {
            if (key == Key::Quit)
            {
                running = false;
                break;
            }
            const Button button = KeyToButton(key);
            joypad.SetButton(button, true);
            release_frame[std::to_underlying(button)] = frame + kHoldFrames;
        }
        if (!running)
        {
            break;
        }

        for (std::size_t i = 0; i < release_frame.size(); ++i)
        {
            if (release_frame[i] == frame)
            {
                joypad.SetButton(static_cast<Button>(i), false);
                release_frame[i] = -1;
            }
        }

        system.RunFrame();
        ++frame;

        constexpr std::string_view status =
            "lameboy | q:quit  arrows/WASD:move  z:A  x:B  enter:start  backspace:select";
        terminal.Render(system.GetPPU().GetFramebuffer(), status);

        next_frame += std::chrono::microseconds(16674);
        const auto now = std::chrono::steady_clock::now();
        if (next_frame > now)
        {
            std::this_thread::sleep_until(next_frame);
        }
        else
        {
            next_frame = now;
        }
    }

    terminal.Restore();
}

void RunTracedFrame(System &system)
{
    PPU &ppu = system.GetBus().GetPPU();
    ppu.ClearFrameComplete();
    while (!ppu.FrameComplete())
    {
        const Word pc = system.GetCPU().registers.pc;
        const Byte opcode = system.GetBus().Read(pc);
        const InstructionDescription &description = GetDescription(opcode);
        std::print("0x{:04x}: {}", pc, description.name);
        for (std::size_t i = 1; i < description.length; ++i)
        {
            std::print(" {:02x}", system.GetBus().Read(static_cast<Word>(pc + i)));
        }
        std::println("");
        static_cast<void>(system.Step());
    }
    ppu.ClearFrameComplete();
}

} // namespace

int main(int argc, char **argv)
{
    Options options;
    if (!ParseArgs(argc, argv, options))
    {
        return EXIT_FAILURE;
    }
    if (options.show_help)
    {
        PrintUsage();
        return EXIT_SUCCESS;
    }

    if (!std::filesystem::exists(options.rom_path))
    {
        std::println(stderr, "ROM does not exist at path {}", options.rom_path);
        return EXIT_FAILURE;
    }

    try
    {
        std::optional<BootRom> boot_rom;
        if (options.boot_rom_path)
        {
            auto loaded_boot_rom = LoadBootRom(*options.boot_rom_path);
            if (!loaded_boot_rom)
            {
                std::println(stderr, "Error: {}", loaded_boot_rom.error());
                return EXIT_FAILURE;
            }
            boot_rom = std::move(*loaded_boot_rom);
        }

        auto cartridge = Cartridge::Load(options.rom_path);
        if (!cartridge)
        {
            std::println(stderr, "Error: {}", cartridge.error());
            return EXIT_FAILURE;
        }
        std::println("{}", cartridge->GetInfo());

        System system(std::move(*cartridge), std::move(boot_rom));
        Joypad &joypad = system.GetBus().GetJoypad();

        if (options.interactive)
        {
            RunInteractive(system);
            return EXIT_SUCCESS;
        }

        for (unsigned frame = 0; frame < options.frames; ++frame)
        {
            for (const PressEvent &press : options.presses)
            {
                if (press.frame == frame)
                {
                    joypad.SetButton(press.button, true);
                }
                else if (frame == press.frame + 5)
                {
                    joypad.SetButton(press.button, false);
                }
            }

            if (options.trace)
            {
                RunTracedFrame(system);
            }
            else
            {
                system.RunFrame();
            }
        }

        if (options.dump_path)
        {
            WritePpm(*options.dump_path, system.GetPPU().GetFramebuffer());
            std::println("Wrote framebuffer to {}", *options.dump_path);
        }
        if (options.show_serial)
        {
            std::print("{}", system.GetBus().SerialOutput());
        }
        std::println("Ran {} frame(s). PC={}", options.frames, ToHex(system.GetCPU().registers.pc));
    }
    catch (const std::exception &exception)
    {
        std::println(stderr, "Error: {}", exception.what());
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
