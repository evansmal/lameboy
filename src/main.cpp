#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "cartridge.hpp"
#include "cpu.hpp"
#include "decoder.hpp"
#include "joypad.hpp"
#include "ppu.hpp"
#include "print.h"
#include "system.hpp"
#include "types.hpp"

namespace
{

struct PressEvent
{
    unsigned frame;
    Button button;
};

struct Options
{
    std::string rom_path;
    unsigned frames = 600;
    std::optional<std::string> dump_path;
    bool trace = false;
    bool show_serial = false;
    std::vector<PressEvent> presses;
};

void PrintUsage()
{
    std::cout << "Usage: lameboy <rom_filepath> [options]\n"
              << "  --frames N          Run N frames (default: 600)\n"
              << "  --dump FILE         Write the final framebuffer as a PPM image\n"
              << "  --trace             Print decoded instructions as they execute\n"
              << "  --serial            Print bytes written to the serial port\n"
              << "  --press FRAME:BTN   Press a button for 5 frames (btn: a, b, start,\n"
              << "                      select, up, down, left, right)\n"
              << "  --help              Show this message\n";
}

std::optional<Button> ParseButton(const std::string &name)
{
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "right")
        return Button::Right;
    if (lower == "left")
        return Button::Left;
    if (lower == "up")
        return Button::Up;
    if (lower == "down")
        return Button::Down;
    if (lower == "a")
        return Button::A;
    if (lower == "b")
        return Button::B;
    if (lower == "select")
        return Button::Select;
    if (lower == "start")
        return Button::Start;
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
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h")
        {
            PrintUsage();
            std::exit(EXIT_SUCCESS);
        }
        else if (arg == "--frames")
        {
            if (i + 1 >= argc)
            {
                std::cerr << "--frames requires a value\n";
                return false;
            }
            options.frames = static_cast<unsigned>(std::stoul(argv[++i]));
        }
        else if (arg == "--dump")
        {
            if (i + 1 >= argc)
            {
                std::cerr << "--dump requires a path\n";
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
        else if (arg == "--press")
        {
            if (i + 1 >= argc)
            {
                std::cerr << "--press requires FRAME:BTN\n";
                return false;
            }
            const std::string spec = argv[++i];
            const auto colon = spec.find(':');
            if (colon == std::string::npos)
            {
                std::cerr << "Invalid --press value: " << spec << "\n";
                return false;
            }
            const auto button = ParseButton(spec.substr(colon + 1));
            if (!button)
            {
                std::cerr << "Unknown button: " << spec.substr(colon + 1) << "\n";
                return false;
            }
            options.presses.push_back(
                {static_cast<unsigned>(std::stoul(spec.substr(0, colon))), *button});
        }
        else if (!arg.empty() && arg[0] == '-')
        {
            std::cerr << "Unknown option: " << arg << "\n";
            return false;
        }
        else if (options.rom_path.empty())
        {
            options.rom_path = arg;
        }
        else
        {
            std::cerr << "Unexpected argument: " << arg << "\n";
            return false;
        }
    }

    if (options.rom_path.empty())
    {
        std::cerr << "Expected path to ROM.\n";
        PrintUsage();
        return false;
    }
    return true;
}

void WritePpm(const std::string &path, const PPU::Framebuffer &framebuffer)
{
    std::ofstream out(path, std::ios::binary);
    if (!out)
    {
        throw std::runtime_error("Could not open " + path + " for writing");
    }
    out << "P6\n" << PPU::ScreenWidth << " " << PPU::ScreenHeight << "\n255\n";
    static constexpr Byte Palette[4] = {255, 170, 85, 0};
    for (const Byte pixel : framebuffer)
    {
        const Byte shade = Palette[pixel & 0x3];
        out.put(static_cast<char>(shade));
        out.put(static_cast<char>(shade));
        out.put(static_cast<char>(shade));
    }
}

void RunTracedFrame(System &system)
{
    auto &ppu = system.GetBus().GetPPU();
    ppu.ClearFrameComplete();
    while (!ppu.FrameComplete())
    {
        const Word pc = system.GetCPU().registers.pc;
        const Byte opcode = system.GetBus().Read(pc);
        const auto &description = GetDescription(opcode);
        std::cout << ToHex(pc) << ": " << description.name;
        for (unsigned i = 1; i < description.length; ++i)
        {
            std::cout << " " << ToHex(system.GetBus().Read(static_cast<Word>(pc + i)));
        }
        std::cout << "\n";
        system.Step();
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

    if (!std::filesystem::exists(options.rom_path))
    {
        std::cerr << "ROM does not exist at path " << options.rom_path << "\n";
        return EXIT_FAILURE;
    }

    try
    {
        Cartridge cartridge = Cartridge::Load(options.rom_path);
        std::cout << cartridge.GetInfo() << "\n";

        System system(std::move(cartridge));
        auto &joypad = system.GetBus().GetJoypad();

        for (unsigned frame = 0; frame < options.frames; ++frame)
        {
            for (const auto &press : options.presses)
            {
                if (press.frame == frame)
                {
                    joypad.SetButton(press.button, true);
                }
                else if (frame >= press.frame + 5 && frame < press.frame + 6)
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
            std::cout << "Wrote framebuffer to " << *options.dump_path << "\n";
        }
        if (options.show_serial)
        {
            std::cout << system.GetBus().SerialOutput();
            std::cout << std::flush;
        }
        std::cout << "Ran " << options.frames << " frame(s). PC="
                  << ToHex(system.GetCPU().registers.pc) << "\n";
    }
    catch (const std::exception &exception)
    {
        std::cerr << "Error: " << exception.what() << "\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
