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
#include <memory>
#include <optional>
#include <print>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "apu.hpp"
#include "bootrom.hpp"
#include "cartridge.hpp"
#include "cpu.hpp"
#include "decoder.hpp"
#include "joypad.hpp"
#include "keymap.hpp"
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
  --audio-out FILE    Record APU output to a 16-bit stereo WAV file
  --state-out FILE    Save machine state after running / before exit
  --state-in FILE     Load machine state before running
  --save-file FILE    Battery save path (default: <rom_path>.sav)
  --no-save           Disable battery save loading and saving
  --trace             Print decoded instructions as they execute
  --serial            Print bytes written to the serial port
  --interactive       Play in the terminal at ~60fps
                      (defaults: p pause, r reset, q quit, Ctrl-C exits)
  --keymap SPEC       Rebind interactive controls with comma-separated
                      action=key pairs. Actions: up, down, left, right, a, b,
                      start, select, pause, reset, quit. Keys: single printable
                      characters (case-insensitive) or up, down, left, right
                      (arrows), enter, space, backspace, tab, escape.
                      Entries apply left-to-right; each replaces that action's
                      previous keys and later entries win key conflicts.
                      e.g. --keymap "up=w,down=s,left=a,right=d,a=z,b=x,quit=q"
  --press FRAME:BTN   Press a button for 5 frames (btn: a, b, start,
                      select, up, down, left, right)
  --help              Show this message

The terminal frontend has no audio playback; use --audio-out to save sound.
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
    std::optional<std::string> audio_out_path;
    std::optional<std::string> state_in_path;
    std::optional<std::string> state_out_path;
    std::optional<std::string> save_file;
    bool no_save = false;
    bool trace = false;
    bool show_serial = false;
    bool interactive = false;
    bool show_help = false;
    KeyMap keymap = KeyMap::Defaults();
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
        else if (arg == "--audio-out")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--audio-out requires a path");
                return false;
            }
            options.audio_out_path = argv[++i];
        }
        else if (arg == "--state-in")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--state-in requires a path");
                return false;
            }
            options.state_in_path = argv[++i];
        }
        else if (arg == "--state-out")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--state-out requires a path");
                return false;
            }
            options.state_out_path = argv[++i];
        }
        else if (arg == "--save-file")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--save-file requires a path");
                return false;
            }
            options.save_file = argv[++i];
        }
        else if (arg == "--no-save")
        {
            options.no_save = true;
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
        else if (arg == "--keymap")
        {
            if (i + 1 >= argc)
            {
                std::println(stderr, "--keymap requires a spec (e.g. \"a=z,start=enter\")");
                return false;
            }
            const std::string_view spec = argv[++i];
            auto parsed = KeyMap::Parse(spec);
            if (!parsed)
            {
                std::println(stderr, "Invalid --keymap '{}': {}", spec, parsed.error());
                return false;
            }
            options.keymap = std::move(*parsed);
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

using SteadyClock = std::chrono::steady_clock;

// Terminal typematic repeats keep refreshing a button's release deadline, so a
// held key stays pressed while taps and released keys let go promptly.
constexpr auto kKeyReleaseTimeout = std::chrono::milliseconds(220);
constexpr std::size_t kButtonCount = 8;

void WriteAudioSamples(std::span<const StereoSample> samples, std::uint32_t sample_rate,
                       const std::filesystem::path &path)
{
    if (!APU::WriteWav(path, samples, sample_rate))
    {
        throw std::runtime_error(std::format("Could not write WAV file {}", path.string()));
    }
    const double seconds =
        static_cast<double>(samples.size()) / static_cast<double>(sample_rate);
    std::println("Wrote audio to {} ({} samples, {:.2f}s)", path.string(), samples.size(),
                 seconds);
}

void SaveAudio(APU &apu, const std::filesystem::path &path)
{
    WriteAudioSamples(apu.Samples(), apu.SampleRate(), path);
}

void AppendSamples(APU &apu, std::vector<StereoSample> &destination)
{
    std::vector<StereoSample> samples = apu.DrainSamples();
    destination.insert(destination.end(), samples.begin(), samples.end());
}

[[nodiscard]] std::optional<Button> ActionToButton(InputAction action) noexcept
{
    switch (action)
    {
    case InputAction::Up:
        return Button::Up;
    case InputAction::Down:
        return Button::Down;
    case InputAction::Left:
        return Button::Left;
    case InputAction::Right:
        return Button::Right;
    case InputAction::A:
        return Button::A;
    case InputAction::B:
        return Button::B;
    case InputAction::Start:
        return Button::Start;
    case InputAction::Select:
        return Button::Select;
    case InputAction::Pause:
    case InputAction::Reset:
    case InputAction::Quit:
        break;
    }
    return std::nullopt;
}

[[nodiscard]] std::string BuildStatus(const KeyMap &keymap, bool paused,
                                      std::string_view notice)
{
    std::string status = "lameboy";
    if (!notice.empty())
    {
        status += std::format(" | {}", notice);
    }
    if (paused)
    {
        status += " | PAUSED";
    }
    status += " |";

    const auto add_hint = [&status, &keymap](InputAction action, std::string_view label) {
        const auto key = keymap.KeyFor(action);
        if (!key)
        {
            return;
        }
        status += ' ';
        status += *key;
        status += ':';
        status += label;
    };
    add_hint(InputAction::Pause, paused ? "resume" : "pause");
    add_hint(InputAction::Reset, "reset");
    add_hint(InputAction::Quit, "quit");
    status += "  (--keymap to rebind)";
    return status;
}

void RunInteractive(std::unique_ptr<System> &system, const std::string &rom_path,
                    const KeyMap &keymap, bool record_audio,
                    std::vector<StereoSample> &recorded_samples)
{
    Terminal terminal;
    terminal.Enter();

    if (record_audio)
    {
        system->GetBus().GetAPU().SetRecording(true);
    }

    std::array<std::optional<SteadyClock::time_point>, kButtonCount> release_deadline{};
    // Pause/reset are edge-triggered: ignore typematic repeats until the key
    // has been quiet for the same timeout used for button release.
    std::optional<SteadyClock::time_point> pause_held_until;
    std::optional<SteadyClock::time_point> reset_held_until;

    [[maybe_unused]] int frame = 0;
    bool paused = false;
    auto notice_until = SteadyClock::time_point::min();
    std::string notice;
    auto next_frame = SteadyClock::now();
    bool running = true;

    while (running)
    {
        const auto now = SteadyClock::now();

        {
            Joypad &joypad = system->GetBus().GetJoypad();
            for (std::size_t i = 0; i < release_deadline.size(); ++i)
            {
                if (release_deadline[i] && now >= *release_deadline[i])
                {
                    joypad.SetButton(static_cast<Button>(i), false);
                    release_deadline[i].reset();
                }
            }
        }

        for (const std::string &token : terminal.PollKeys())
        {
            if (token == kTerminalInterruptToken)
            {
                running = false;
                break;
            }
            const auto action = keymap.Lookup(token);
            if (!action)
            {
                continue;
            }

            if (const auto button = ActionToButton(*action))
            {
                system->GetBus().GetJoypad().SetButton(*button, true);
                release_deadline[static_cast<std::size_t>(std::to_underlying(*button))] =
                    now + kKeyReleaseTimeout;
                continue;
            }

            switch (*action)
            {
            case InputAction::Pause:
                if (pause_held_until && now < *pause_held_until)
                {
                    pause_held_until = now + kKeyReleaseTimeout;
                    break;
                }
                pause_held_until = now + kKeyReleaseTimeout;
                paused = !paused;
                break;
            case InputAction::Reset:
                if (reset_held_until && now < *reset_held_until)
                {
                    reset_held_until = now + kKeyReleaseTimeout;
                    break;
                }
                reset_held_until = now + kKeyReleaseTimeout;
                if (auto cartridge = Cartridge::Load(rom_path))
                {
                    if (record_audio)
                    {
                        AppendSamples(system->GetBus().GetAPU(), recorded_samples);
                    }
                    system = std::make_unique<System>(std::move(*cartridge));
                    if (record_audio)
                    {
                        system->GetBus().GetAPU().SetRecording(true);
                    }
                    release_deadline.fill(std::nullopt);
                    frame = 0;
                    paused = false;
                    notice = "RESET";
                }
                else
                {
                    notice = "RESET FAILED";
                }
                notice_until = now + std::chrono::seconds(1);
                break;
            case InputAction::Quit:
                running = false;
                break;
            default:
                break;
            }
            if (!running)
            {
                break;
            }
        }
        if (!running)
        {
            break;
        }

        if (!paused)
        {
            system->RunFrame();
            ++frame;
        }

        const std::string status =
            BuildStatus(keymap, paused, now < notice_until ? std::string_view(notice)
                                                            : std::string_view{});
        terminal.Render(system->GetPPU().GetFramebuffer(), status);

        next_frame += std::chrono::microseconds(16674);
        const auto after_render = SteadyClock::now();
        if (next_frame > after_render)
        {
            std::this_thread::sleep_until(next_frame);
        }
        else
        {
            next_frame = after_render;
        }
    }

    if (record_audio)
    {
        AppendSamples(system->GetBus().GetAPU(), recorded_samples);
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

        auto system = std::make_unique<System>(std::move(*cartridge), std::move(boot_rom));
        Joypad &joypad = system->GetBus().GetJoypad();
        APU &apu = system->GetBus().GetAPU();
        apu.ClearSamples();
        apu.SetRecording(options.audio_out_path.has_value());

        const std::string save_path =
            options.save_file.value_or(options.rom_path + ".sav");

        if (system->GetBus().GetCartridge().HasBattery() && !options.no_save)
        {
            auto load_result = system->GetBus().GetCartridge().LoadBatteryRam(save_path);
            if (!load_result)
            {
                std::println(stderr, "Error: {}", load_result.error());
                return EXIT_FAILURE;
            }
        }

        if (options.state_in_path)
        {
            std::ifstream in(*options.state_in_path, std::ios::binary);
            if (!in)
            {
                std::println(stderr, "Error: Could not open save state {}",
                             *options.state_in_path);
                return EXIT_FAILURE;
            }
            const std::vector<Byte> state_bytes{
                std::istreambuf_iterator<char>(in),
                std::istreambuf_iterator<char>()};
            if (in.bad())
            {
                std::println(stderr, "Error: Could not read save state {}",
                             *options.state_in_path);
                return EXIT_FAILURE;
            }
            auto load_result = system->LoadState(state_bytes);
            if (!load_result)
            {
                std::println(stderr, "Error: Failed to load save state {}: {}",
                             *options.state_in_path, load_result.error());
                return EXIT_FAILURE;
            }
            std::println("Loaded save state from {}", *options.state_in_path);
        }

        auto finish = [&]() -> bool {
            bool ok = true;
            Cartridge &loaded_cartridge = system->GetBus().GetCartridge();
            if (loaded_cartridge.HasBattery() && !options.no_save)
            {
                auto save_result = loaded_cartridge.SaveBatteryRam(save_path);
                if (!save_result)
                {
                    std::println(stderr, "Error: {}", save_result.error());
                    ok = false;
                }
            }
            if (options.state_out_path)
            {
                const std::vector<Byte> state_bytes = system->SaveState();
                std::ofstream out(*options.state_out_path,
                                  std::ios::binary | std::ios::trunc);
                if (!out)
                {
                    std::println(stderr, "Error: Could not open save state {} for writing",
                                 *options.state_out_path);
                    ok = false;
                }
                else
                {
                    out.write(reinterpret_cast<const char *>(state_bytes.data()),
                              static_cast<std::streamsize>(state_bytes.size()));
                    out.flush();
                    if (!out)
                    {
                        std::println(stderr, "Error: Could not write save state {}",
                                     *options.state_out_path);
                        ok = false;
                    }
                    else
                    {
                        std::println("Wrote save state to {}", *options.state_out_path);
                    }
                }
            }
            return ok;
        };

        if (options.interactive)
        {
            std::vector<StereoSample> recorded_samples;
            RunInteractive(system, options.rom_path, options.keymap,
                           options.audio_out_path.has_value(), recorded_samples);
            if (options.audio_out_path)
            {
                WriteAudioSamples(recorded_samples, system->GetBus().GetAPU().SampleRate(),
                                  *options.audio_out_path);
            }
            return finish() ? EXIT_SUCCESS : EXIT_FAILURE;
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
                RunTracedFrame(*system);
            }
            else
            {
                system->RunFrame();
            }
        }

        if (options.dump_path)
        {
            WritePpm(*options.dump_path, system->GetPPU().GetFramebuffer());
            std::println("Wrote framebuffer to {}", *options.dump_path);
        }
        if (options.audio_out_path)
        {
            SaveAudio(apu, *options.audio_out_path);
        }
        if (options.show_serial)
        {
            std::print("{}", system->GetBus().SerialOutput());
        }
        std::println("Ran {} frame(s). PC={}", options.frames,
                     ToHex(system->GetCPU().registers.pc));
        if (!finish())
        {
            return EXIT_FAILURE;
        }
    }
    catch (const std::exception &exception)
    {
        std::println(stderr, "Error: {}", exception.what());
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
