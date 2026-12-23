#include "cartridge.hpp"
#include "joypad.hpp"
#include "ppu.hpp"
#include "system.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <print>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

int gFailures = 0;

void Check(bool condition, std::string_view message)
{
    if (!condition)
    {
        std::println(stderr, "FAIL: {}", message);
        ++gFailures;
    }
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

constexpr std::size_t kBankSize = 0x4000;
constexpr Byte kBank0Fill = 0xA5;

Byte ComputeChecksum(const std::vector<Byte> &rom)
{
    Byte x = 0;
    for (std::size_t i = 0x0134; i <= 0x014C; ++i)
    {
        x = static_cast<Byte>(x - rom[i] - 1);
    }
    return x;
}

void WriteTitle(std::vector<Byte> &rom, const std::string &title)
{
    for (std::size_t i = 0; i < 16; ++i)
    {
        rom[0x0134 + i] =
            i < title.size() ? static_cast<Byte>(title[i]) : static_cast<Byte>(0);
    }
}

Byte ExpectedBankByte(std::size_t bank)
{
    if (bank == 0)
    {
        return kBank0Fill;
    }
    return static_cast<Byte>(bank & 0xFF);
}

std::vector<Byte> BuildRom(std::size_t size, CartridgeType type, Byte romCode,
                           Byte ramCode, const std::string &title)
{
    std::vector<Byte> rom(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        rom[i] = ExpectedBankByte(i / kBankSize);
    }
    WriteTitle(rom, title);
    rom[0x0147] = static_cast<Byte>(type);
    rom[0x0148] = romCode;
    rom[0x0149] = ramCode;
    rom[0x014A] = 0;
    rom[0x014B] = 0;
    rom[0x014C] = 0;
    rom[0x014D] = ComputeChecksum(rom);
    return rom;
}

Cartridge CartridgeFrom(std::vector<Byte> rom)
{
    auto result = Cartridge::FromBytes(std::move(rom));
    if (!result)
    {
        throw std::runtime_error(result.error());
    }
    return std::move(*result);
}

void TapButton(System &system, Button button, unsigned holdFrames = 5,
               unsigned settleFrames = 55)
{
    Joypad &joypad = system.GetBus().GetJoypad();
    joypad.SetButton(button, true);
    system.RunFrames(holdFrames);
    joypad.SetButton(button, false);
    system.RunFrames(settleFrames);
}

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

struct DisplayState
{
    Byte ly = 0;
    Byte mode = 0;
    unsigned dots = 0;
    Byte lcdc = 0;
    Byte stat = 0;
    Byte windowLine = 0;
    bool coincidence = false;

    bool operator==(const DisplayState &) const = default;
};

DisplayState CaptureDisplay(const System &system)
{
    const PPU &ppu = system.GetPPU();
    return DisplayState{ppu.Ly(), ppu.Mode(), ppu.Dots(), ppu.Lcdc(),
                        ppu.StatRegister(), ppu.WindowLine(), ppu.Coincidence()};
}

std::uint64_t HashBytes(std::span<const Byte> bytes)
{
    std::uint64_t hash = kFnvOffset;
    for (const Byte value : bytes)
    {
        hash ^= value;
        hash *= kFnvPrime;
    }
    return hash;
}

std::uint64_t HashMachine(const System &system)
{
    std::uint64_t hash = HashBytes(system.GetPPU().GetFramebuffer());
    auto mix = [&hash](std::uint64_t value) {
        for (unsigned i = 0; i < 8; ++i)
        {
            hash ^= (value >> (i * 8u)) & 0xFFu;
            hash *= kFnvPrime;
        }
    };
    const DisplayState display = CaptureDisplay(system);
    mix(display.ly);
    mix(display.mode);
    mix(display.dots);
    mix(display.lcdc);
    mix(display.stat);
    mix(display.windowLine);
    mix(display.coincidence ? 1u : 0u);
    const CPU &cpu = system.GetCPU();
    mix(cpu.registers.sp);
    mix(cpu.registers.pc);
    mix(cpu.registers.a);
    mix(cpu.registers.b);
    mix(cpu.registers.c);
    mix(cpu.registers.d);
    mix(cpu.registers.e);
    mix(cpu.registers.f);
    mix(cpu.registers.h);
    mix(cpu.registers.l);
    mix(cpu.ime ? 1u : 0u);
    mix(cpu.halted ? 1u : 0u);
    mix(cpu.stopped ? 1u : 0u);
    mix(system.InstructionCount());
    return hash;
}

std::filesystem::path TempPath(std::string_view name)
{
    return std::filesystem::temp_directory_path() /
           (std::string("lameboy_state_test_") + std::string(name));
}

void RemoveSaveFiles(const std::filesystem::path &path)
{
    std::error_code error;
    std::filesystem::remove(path, error);
    std::filesystem::remove(path.string() + ".tmp", error);
    std::filesystem::remove(path.string() + ".rtc", error);
    std::filesystem::remove(path.string() + ".rtc.tmp", error);
}

void WriteRawFile(const std::filesystem::path &path, std::span<const Byte> bytes)
{
    std::ofstream out{path, std::ios::binary | std::ios::trunc};
    if (!out)
    {
        throw std::runtime_error(std::format("Could not open {}", path.string()));
    }
    if (!bytes.empty())
    {
        out.write(reinterpret_cast<const char *>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    if (!out)
    {
        throw std::runtime_error(std::format("Could not write {}", path.string()));
    }
}

std::uint64_t Fnv1a64(std::span<const Byte> bytes)
{
    std::uint64_t hash = kFnvOffset;
    for (const Byte value : bytes)
    {
        hash ^= value;
        hash *= kFnvPrime;
    }
    return hash;
}

void WriteLe64(std::span<Byte> out, std::uint64_t value)
{
    for (std::size_t i = 0; i < 8; ++i)
    {
        out[i] = static_cast<Byte>((value >> (i * 8u)) & 0xFFu);
    }
}

void RecomputeStateChecksum(std::vector<Byte> &state)
{
    const std::span<Byte> view{state};
    const std::uint64_t checksum =
        Fnv1a64(view.first(state.size() - 8));
    WriteLe64(view.last(8), checksum);
}

void TestTetrisFrame600RoundTrip()
{
    System system(LoadRom("roms/Tetris.gb"));
    system.RunFrames(600);

    const std::vector<Byte> saved = system.SaveState();
    Check(saved.size() > 1024, "Tetris state should be non-trivial in size");
    Check(saved.size() > 8 && saved[0] == 'L' && saved[1] == 'B' &&
              saved[2] == 'S' && saved[3] == 'V',
          "save state should begin with LBSV magic");
    Check(saved[8] == 1 && saved[9] == 0 && saved[10] == 0 && saved[11] == 0,
          "save state header version should be 1 (little endian)");

    const PPU::Framebuffer savedFramebuffer = system.GetPPU().GetFramebuffer();
    const DisplayState savedDisplay = CaptureDisplay(system);
    const std::size_t savedInstructions = system.InstructionCount();

    system.RunFrames(60);
    const PPU::Framebuffer expectedFramebuffer = system.GetPPU().GetFramebuffer();
    const DisplayState expectedDisplay = CaptureDisplay(system);
    const std::uint64_t expectedHash = HashMachine(system);

    auto loadResult = system.LoadState(saved);
    Check(loadResult.has_value(),
          loadResult ? "Tetris state load should succeed"
                     : std::format("Tetris state load failed: {}", loadResult.error()));
    Check(system.GetPPU().GetFramebuffer() == savedFramebuffer,
          "load should restore the saved framebuffer");
    Check(CaptureDisplay(system) == savedDisplay,
          "load should restore saved display state");
    Check(system.InstructionCount() == savedInstructions,
          "load should restore instruction count");
    Check(system.SaveState() == saved,
          "saving immediately after load should reproduce the saved state");

    system.RunFrames(60);
    Check(system.GetPPU().GetFramebuffer() == expectedFramebuffer,
          "60 frames after reload should match original continuation framebuffer");
    Check(CaptureDisplay(system) == expectedDisplay,
          "60 frames after reload should match original display state");
    Check(HashMachine(system) == expectedHash,
          "60 frames after reload should match original continuation hash");

    // Also load into a fresh System instance.
    System fresh(LoadRom("roms/Tetris.gb"));
    auto freshLoad = fresh.LoadState(saved);
    Check(freshLoad.has_value(), "loading Tetris state into a fresh System should succeed");
    fresh.RunFrames(60);
    Check(HashMachine(fresh) == expectedHash,
          "fresh System loaded state should continue identically");
}

void TestTetrisMidFrameGameplayState()
{
    System system(LoadRom("roms/Tetris.gb"));
    system.RunFrames(600);
    // Navigate title -> options -> level select -> gameplay.
    TapButton(system, Button::Start);
    TapButton(system, Button::Start);
    TapButton(system, Button::Start, 5, 150);
    system.RunFrames(120);

    // Advance to the middle of a visible scanline in gameplay.
    PPU &ppu = system.GetBus().GetPPU();
    unsigned guard = 0;
    while (!(ppu.Ly() == 70 && ppu.Mode() == 3 && ppu.Dots() >= 120) &&
           guard < 2'000'000)
    {
        static_cast<void>(system.Step());
        ++guard;
    }
    Check(ppu.Ly() == 70 && ppu.Mode() == 3,
          "should reach a mid-frame PPU state during gameplay");

    Joypad &joypad = system.GetBus().GetJoypad();
    joypad.SetButton(Button::Left, true);
    joypad.SetButton(Button::A, true);
    system.GetBus().Write(0xFF00, 0x10);

    const std::vector<Byte> saved = system.SaveState();
    const std::size_t savedInstructions = system.InstructionCount();
    const DisplayState savedDisplay = CaptureDisplay(system);
    const Byte savedJoypadRead = system.GetBus().Read(0xFF00);

    auto advance = [](System &target) {
        for (unsigned i = 0; i < 10000; ++i)
        {
            static_cast<void>(target.Step());
        }
        target.RunFrames(25);
    };

    advance(system);
    const std::uint64_t expectedHash = HashMachine(system);
    const DisplayState expectedDisplay = CaptureDisplay(system);

    auto loadResult = system.LoadState(saved);
    Check(loadResult.has_value(),
          loadResult ? "mid-frame gameplay state load should succeed"
                     : std::format("mid-frame gameplay load failed: {}", loadResult.error()));
    Check(system.InstructionCount() == savedInstructions,
          "mid-frame load should restore instruction count");
    Check(CaptureDisplay(system) == savedDisplay,
          "mid-frame load should restore PPU dots/LY/mode");
    Check(system.GetBus().GetJoypad().IsPressed(Button::A) &&
              system.GetBus().GetJoypad().IsPressed(Button::Left),
          "mid-frame load should restore joypad button state");
    Check(system.GetBus().Read(0xFF00) == savedJoypadRead,
          "mid-frame load should restore joypad register state");

    advance(system);
    Check(HashMachine(system) == expectedHash,
          "mid-frame continuation hash should match after reload");
    Check(CaptureDisplay(system) == expectedDisplay,
          "mid-frame continuation display state should match after reload");
}

void TestTetrisRoundTripIntermissionToGameplay()
{
    System system(LoadRom("roms/Tetris.gb"));
    system.RunFrames(600);
    const std::vector<Byte> titleState = system.SaveState();
    const PPU::Framebuffer titleFramebuffer = system.GetPPU().GetFramebuffer();

    TapButton(system, Button::Start);
    TapButton(system, Button::Start);
    TapButton(system, Button::Start, 5, 150);
    system.RunFrames(60);
    const std::vector<Byte> gameplayState = system.SaveState();
    const PPU::Framebuffer gameplayFramebuffer = system.GetPPU().GetFramebuffer();
    Check(gameplayFramebuffer != titleFramebuffer,
          "gameplay framebuffer should differ from title/intermission");

    auto loadTitle = system.LoadState(titleState);
    Check(loadTitle.has_value(), "loading title/intermission state should succeed");
    Check(system.GetPPU().GetFramebuffer() == titleFramebuffer,
          "title/intermission state should restore its framebuffer");
    TapButton(system, Button::Start);
    TapButton(system, Button::Start);
    TapButton(system, Button::Start, 5, 150);
    system.RunFrames(60);
    Check(system.GetPPU().GetFramebuffer() == gameplayFramebuffer,
          "replaying inputs from intermission state should reach same gameplay frame");
    Check(system.SaveState() == gameplayState,
          "replaying inputs from intermission state should reconstruct gameplay state");

    auto loadGameplay = system.LoadState(gameplayState);
    Check(loadGameplay.has_value(), "loading gameplay state should succeed");
    system.RunFrames(40);
    const std::uint64_t expectedHash = HashMachine(system);
    auto reloadGameplay = system.LoadState(gameplayState);
    Check(reloadGameplay.has_value(), "reloading gameplay state should succeed");
    system.RunFrames(40);
    Check(HashMachine(system) == expectedHash,
          "gameplay state round-trip should continue identically");
}

void TestCartridgeBankSwitchRamTimerJoypadState()
{
    auto rom = BuildRom(0x10000, CartridgeType::Mbc1RamBattery, 1, 2, "MBC1STAT");
    // Simple infinite loop at the entry point so frames can run.
    rom[0x0100] = 0x00; // NOP
    rom[0x0101] = 0xC3; // JP 0x0100
    rom[0x0102] = 0x00;
    rom[0x0103] = 0x01;
    Cartridge cart = CartridgeFrom(std::move(rom));
    System system(std::move(cart));
    Bus &bus = system.GetBus();
    Cartridge &c = bus.GetCartridge();

    c.Write(0x0000, 0x0A); // Enable RAM.
    c.Write(0x2000, 0x02); // ROM bank low = 2.
    c.Write(0x4000, 0x01); // Bank high = 1, RAM bank 1.
    c.Write(0x6000, 0x01); // MBC1 mode 1.
    c.WriteRam(0xA000, 0x42);
    c.WriteRam(0xBFFF, 0x99);

    bus.Write(0xFF04, 0x00);
    bus.Write(0xFF05, 0x40); // TIMA
    bus.Write(0xFF06, 0x80); // TMA
    bus.Write(0xFF07, 0x05); // Enabled, 16-cycle clock.

    bus.Write(0xFF00, 0x10); // Select direction keys.
    bus.GetJoypad().SetButton(Button::Right, true);
    bus.GetJoypad().SetButton(Button::Up, true);

    system.RunFrames(3);
    // Mid-frame-ish partial progress.
    for (unsigned i = 0; i < 777; ++i)
    {
        static_cast<void>(system.Step());
    }

    const std::vector<Byte> saved = system.SaveState();
    const Byte timerDiv = bus.Read(0xFF04);
    const Byte timerTima = bus.Read(0xFF05);
    const Byte timerTma = bus.Read(0xFF06);
    const Byte timerTac = bus.Read(0xFF07);
    const Byte joypadRead = bus.Read(0xFF00);
    const std::size_t savedInstructions = system.InstructionCount();

    // Mutate every relevant subsystem.
    c.Write(0x0000, 0x00); // Disable RAM.
    c.Write(0x2000, 0x03);
    c.Write(0x4000, 0x00);
    c.Write(0x6000, 0x00);
    c.WriteRam(0xA000, 0x11);
    bus.Write(0xFF05, 0x00);
    bus.Write(0xFF06, 0x00);
    bus.Write(0xFF07, 0x00);
    bus.Write(0xFF00, 0x20);
    bus.GetJoypad().SetButton(Button::Right, false);
    bus.GetJoypad().SetButton(Button::Up, false);

    auto loadResult = system.LoadState(saved);
    Check(loadResult.has_value(),
          loadResult ? "cartridge state load should succeed"
                     : std::format("cartridge state load failed: {}", loadResult.error()));
    Check(system.SaveState() == saved,
          "cartridge/RAM/timer/joypad state should round-trip exactly");
    Check(c.Read(0x4000) == ExpectedBankByte(2),
          "MBC1 ROM bank selection should be restored");
    Check(c.ReadRam(0xA000) == 0x42 && c.ReadRam(0xBFFF) == 0x99,
          "MBC1 RAM bank selection and RAM contents should be restored");
    Check(bus.Read(0xFF04) == timerDiv && bus.Read(0xFF05) == timerTima &&
              bus.Read(0xFF06) == timerTma && bus.Read(0xFF07) == timerTac,
          "timer registers should be restored");
    Check(bus.Read(0xFF00) == joypadRead &&
              bus.GetJoypad().IsPressed(Button::Right) &&
              bus.GetJoypad().IsPressed(Button::Up),
          "joypad select and pressed state should be restored");
    Check(system.InstructionCount() == savedInstructions,
          "instruction count should be restored");

    auto advance = [](System &target) {
        target.RunFrames(15);
        for (unsigned i = 0; i < 1234; ++i)
        {
            static_cast<void>(target.Step());
        }
    };
    advance(system);
    const std::uint64_t expectedHash = HashMachine(system);
    auto reload = system.LoadState(saved);
    Check(reload.has_value(), "reloading cartridge state should succeed");
    advance(system);
    Check(HashMachine(system) == expectedHash,
          "continuation after cartridge state reload should match");
}

void TestPokemonBlueStateWithMbc3RamAndRtc()
{
    std::int64_t fakeNow = 1'700'000'000;
    Cartridge cart = LoadRom("roms/Pokemon Blue.gb");
    Check(cart.HasBattery(), "Pokemon Blue should be battery backed");
    Check(cart.HasRtc(), "Pokemon Blue MBC3 cartridge should expose RTC");
    cart.SetRtcTimeSource([&fakeNow]() -> std::int64_t { return fakeNow; });
    System system(std::move(cart));
    system.RunFrames(120);
    Cartridge &c = system.GetBus().GetCartridge();
    Check(c.RamSize() == 32768, "Pokemon Blue should have 32 KiB cartridge RAM");

    c.Write(0x0000, 0x0A);
    for (Byte bank = 0; bank < 4; ++bank)
    {
        c.Write(0x4000, bank);
        c.WriteRam(0xA000, static_cast<Byte>(0x10 + bank));
        c.WriteRam(0xBFFF, static_cast<Byte>(0x80 + bank));
    }

    auto selectRtc = [&c](Byte reg) { c.Write(0x4000, reg); };
    auto writeRtc = [&c, &selectRtc](Byte reg, Byte value) {
        selectRtc(reg);
        c.WriteRam(0xA000, value);
    };
    auto readRtc = [&c, &selectRtc](Byte reg) -> Byte {
        selectRtc(reg);
        return c.ReadRam(0xA000);
    };
    auto latch = [&c]() {
        c.Write(0x6000, 0x00);
        c.Write(0x6000, 0x01);
    };

    writeRtc(0x08, 10);   // Seconds
    writeRtc(0x09, 20);   // Minutes
    writeRtc(0x0A, 3);    // Hours
    writeRtc(0x0B, 0x34); // Day low
    writeRtc(0x0C, 0x01); // Day high (day 0x134)
    latch();
    Check(readRtc(0x08) == 10 && readRtc(0x09) == 20 &&
              readRtc(0x0A) == 3 && readRtc(0x0B) == 0x34 &&
              readRtc(0x0C) == 0x01,
          "Pokemon RTC should latch written values");

    fakeNow += 3661; // +1h1m1s -> 04:21:11.
    latch();
    Check(readRtc(0x08) == 11 && readRtc(0x09) == 21 &&
              readRtc(0x0A) == 4 && readRtc(0x0B) == 0x34 &&
              readRtc(0x0C) == 0x01,
          "Pokemon RTC should advance with wall clock");

    const std::int64_t savedNow = fakeNow;
    const std::vector<Byte> saved = system.SaveState();
    const DisplayState savedDisplay = CaptureDisplay(system);
    const std::size_t savedInstructions = system.InstructionCount();

    // Mutate cartridge RAM/RTC/banking and run frames.
    c.Write(0x0000, 0x0A);
    c.Write(0x4000, 0x00);
    c.WriteRam(0xA000, 0xEE);
    selectRtc(0x08);
    c.WriteRam(0xA000, 55);
    c.Write(0x0000, 0x00);
    system.RunFrames(8);

    auto loadResult = system.LoadState(saved);
    Check(loadResult.has_value(),
          loadResult ? "Pokemon Blue state load should succeed"
                     : std::format("Pokemon Blue state load failed: {}", loadResult.error()));
    Check(CaptureDisplay(system) == savedDisplay &&
              system.InstructionCount() == savedInstructions,
          "Pokemon state load should restore CPU/PPU/instruction state");
    Check(system.SaveState() == saved,
          "Pokemon state should round-trip exactly while fake clock is unchanged");

    c.Write(0x0000, 0x0A);
    c.Write(0x4000, 0x01);
    Check(c.ReadRam(0xA000) == 0x11 && c.ReadRam(0xBFFF) == 0x81,
          "Pokemon MBC3 RAM bank and contents should be restored");
    c.Write(0x4000, 0x03);
    Check(c.ReadRam(0xA000) == 0x13 && c.ReadRam(0xBFFF) == 0x83,
          "Pokemon MBC3 RAM bank 3 should be restored");
    Check(readRtc(0x08) == 11 && readRtc(0x09) == 21 &&
              readRtc(0x0A) == 4 && readRtc(0x0B) == 0x34 &&
              readRtc(0x0C) == 0x01,
          "Pokemon RTC latched registers should be restored");

    // RTC wall-clock progression continues from restored anchor.
    fakeNow = savedNow + 3600;
    latch();
    Check(readRtc(0x0A) == 5 && readRtc(0x09) == 21 && readRtc(0x08) == 11,
          "Pokemon RTC should continue advancing after state load");
    Check(readRtc(0x0B) == 0x34 && readRtc(0x0C) == 0x01,
          "Pokemon RTC day should remain unchanged after one hour");

    // Framebuffer continuation after restoring state and fake time.
    fakeNow = savedNow;
    auto reload = system.LoadState(saved);
    Check(reload.has_value(), "reloading Pokemon state should succeed");
    fakeNow = savedNow;
    system.RunFrames(20);
    const std::uint64_t expectedHash = HashMachine(system);
    auto reloadAgain = system.LoadState(saved);
    Check(reloadAgain.has_value(), "reloading Pokemon state again should succeed");
    fakeNow = savedNow;
    system.RunFrames(20);
    Check(HashMachine(system) == expectedHash,
          "Pokemon Blue state round-trip should continue identically");
}

void TestStateValidationAndAtomicity()
{
    System system(LoadRom("roms/Tetris.gb"));
    system.RunFrames(90);
    const std::vector<Byte> valid = system.SaveState();
    const PPU::Framebuffer beforeFramebuffer = system.GetPPU().GetFramebuffer();
    const Word beforePc = system.GetCPU().registers.pc;
    const std::size_t beforeInstructions = system.InstructionCount();

    auto checkRejected = [&](std::span<const Byte> candidate,
                             std::string_view expectedSubstring,
                             std::string_view label) {
        const auto result = system.LoadState(candidate);
        const std::string description(label);
        Check(!result.has_value(),
              std::format("{} should be rejected", description));
        if (!result)
        {
            Check(result.error().find(expectedSubstring) != std::string::npos,
                  std::format("{} error '{}' should contain '{}'", description,
                              result.error(), expectedSubstring));
        }
        Check(system.SaveState() == valid,
              std::format("{} should not mutate existing System state", description));
        Check(system.GetPPU().GetFramebuffer() == beforeFramebuffer &&
                  system.GetCPU().registers.pc == beforePc &&
                  system.InstructionCount() == beforeInstructions,
              std::format("{} should leave framebuffer/CPU/count untouched", description));
    };

    const std::array<Byte, 32> garbage{};
    checkRejected(garbage, "bad magic", "garbage bytes");
    checkRejected(std::span<const Byte>{}, "truncated", "empty state");

    for (const std::size_t size : {std::size_t{1}, std::size_t{7}, std::size_t{12},
                                   valid.size() / 2, valid.size() - 1})
    {
        checkRejected(std::span<const Byte>{valid}.first(size), "save state",
                      std::format("truncated state ({} bytes)", size));
    }
    // Truncated but still long enough to carry a checksum-looking tail.
    checkRejected(std::span<const Byte>{valid}.first(valid.size() - 9),
                  "corrupt", "truncated payload with shifted checksum");

    std::vector<Byte> corrupt = valid;
    corrupt[valid.size() / 2] ^= 0xFF;
    checkRejected(corrupt, "checksum", "corrupt payload byte");

    std::vector<Byte> wrongVersion = valid;
    wrongVersion[8] = 2;
    checkRejected(wrongVersion, "version", "wrong format version");

    std::vector<Byte> wrongSectionVersion = valid;
    wrongSectionVersion[16] = 2; // First section starts at offset 12; version at +4.
    RecomputeStateChecksum(wrongSectionVersion);
    checkRejected(wrongSectionVersion, "section version", "wrong section version");

    // Loading a Tetris state into a different ROM must fail without mutation.
    auto otherRom = BuildRom(0x10000, CartridgeType::Mbc1RamBattery, 1, 2, "OTHER");
    otherRom[0x0100] = 0x00;
    otherRom[0x0101] = 0xC3;
    otherRom[0x0102] = 0x00;
    otherRom[0x0103] = 0x01;
    System other(CartridgeFrom(std::move(otherRom)));
    other.RunFrames(5);
    const std::vector<Byte> otherBefore = other.SaveState();
    auto mismatch = other.LoadState(valid);
    Check(!mismatch.has_value(), "state from a different ROM should be rejected");
    if (!mismatch)
    {
        Check(mismatch.error().find("ROM") != std::string::npos,
              std::format("wrong-ROM error should mention ROM: {}", mismatch.error()));
    }
    Check(other.SaveState() == otherBefore,
          "wrong-ROM load should not mutate the target System");
}

void TestBatterySupportFlags()
{
    auto checkFlag = [](CartridgeType type, bool expected, std::string_view label) {
        auto rom = BuildRom(0x8000, type, 0, 1, std::string(label));
        auto cart = Cartridge::FromBytes(std::move(rom));
        Check(cart.has_value(), std::format("{} should load", label));
        if (cart)
        {
            Check(cart->HasBattery() == expected,
                  std::format("HasBattery() for {} should be {}", label, expected));
        }
    };
    checkFlag(CartridgeType::RomRamBattery, true, "ROM+RAM+BATTERY");
    checkFlag(CartridgeType::Mbc1RamBattery, true, "MBC1+RAM+BATTERY");
    checkFlag(CartridgeType::Mbc2Battery, true, "MBC2+BATTERY");
    checkFlag(CartridgeType::Mmm01RamBattery, true, "MMM01+RAM+BATTERY");
    checkFlag(CartridgeType::Mbc3TimerBattery, true, "MBC3+TIMER+BATTERY");
    checkFlag(CartridgeType::Mbc3TimerRamBattery, true, "MBC3+TIMER+RAM+BATTERY");
    checkFlag(CartridgeType::Mbc3RamBattery, true, "MBC3+RAM+BATTERY");
    checkFlag(CartridgeType::Mbc5RamBattery, true, "MBC5+RAM+BATTERY");
    checkFlag(CartridgeType::Mbc5RumbleRamBattery, true, "MBC5+RUMBLE+RAM+BATTERY");
    checkFlag(CartridgeType::Mbc7SensorRumbleRamBattery, true,
              "MBC7+SENSOR+RUMBLE+RAM+BATTERY");
    checkFlag(CartridgeType::PocketCamera, true, "Pocket Camera");
    checkFlag(CartridgeType::BandaiTama5, true, "Bandai TAMA5");
    checkFlag(CartridgeType::HuC3, true, "HuC3");
    checkFlag(CartridgeType::HuC1RamBattery, true, "HuC1+RAM+BATTERY");

    checkFlag(CartridgeType::RomOnly, false, "ROM ONLY");
    checkFlag(CartridgeType::Mbc1, false, "MBC1");
    checkFlag(CartridgeType::Mbc1Ram, false, "MBC1+RAM");
    checkFlag(CartridgeType::RomRam, false, "ROM+RAM");
    checkFlag(CartridgeType::Mbc2, false, "MBC2");
    checkFlag(CartridgeType::Mbc3, false, "MBC3");
    checkFlag(CartridgeType::Mbc3Ram, false, "MBC3+RAM");
    checkFlag(CartridgeType::Mbc5, false, "MBC5");
    checkFlag(CartridgeType::Mbc5Ram, false, "MBC5+RAM");
    checkFlag(CartridgeType::Mbc5RumbleRam, false, "MBC5+RUMBLE+RAM");
}

void TestBatterySaveRoundTripMbc1()
{
    const auto path = TempPath("mbc1.sav");
    RemoveSaveFiles(path);
    auto rom = BuildRom(0x10000, CartridgeType::Mbc1RamBattery, 1, 2, "MBC1BATT");

    Cartridge original = CartridgeFrom(rom);
    Check(original.HasBattery(), "MBC1+RAM+BATTERY should report battery");
    original.Write(0x0000, 0x0A);
    for (std::size_t i = 0; i < 8192; ++i)
    {
        original.WriteRam(static_cast<Word>(0xA000 + (i & 0x1FFF)),
                          static_cast<Byte>((i * 7u + 3u) & 0xFFu));
    }
    auto saveResult = original.SaveBatteryRam(path.string());
    Check(saveResult.has_value(),
          saveResult ? "MBC1 battery save should succeed"
                     : std::format("MBC1 battery save failed: {}", saveResult.error()));
    Check(std::filesystem::exists(path) &&
              std::filesystem::file_size(path) == 8192,
          "MBC1 battery save file should be 8192 bytes");

    Cartridge loaded = CartridgeFrom(rom);
    auto loadResult = loaded.LoadBatteryRam(path.string());
    Check(loadResult.has_value(),
          loadResult ? "MBC1 battery load should succeed"
                     : std::format("MBC1 battery load failed: {}", loadResult.error()));
    loaded.Write(0x0000, 0x0A);
    bool allMatch = true;
    for (std::size_t i = 0; i < 8192; ++i)
    {
        const Byte expected = static_cast<Byte>((i * 7u + 3u) & 0xFFu);
        if (loaded.ReadRam(static_cast<Word>(0xA000 + (i & 0x1FFF))) != expected)
        {
            allMatch = false;
            break;
        }
    }
    Check(allMatch, "MBC1 battery load should restore all RAM bytes");

    // Missing file is ignored and leaves RAM zeroed.
    const auto missingPath = TempPath("missing_mbc1.sav");
    RemoveSaveFiles(missingPath);
    Cartridge missingCart = CartridgeFrom(rom);
    auto missingResult = missingCart.LoadBatteryRam(missingPath.string());
    Check(missingResult.has_value(), "missing battery save should be ignored");
    missingCart.Write(0x0000, 0x0A);
    bool allZero = true;
    for (std::size_t i = 0; i < 8192; ++i)
    {
        if (missingCart.ReadRam(static_cast<Word>(0xA000 + (i & 0x1FFF))) != 0)
        {
            allZero = false;
            break;
        }
    }
    Check(allZero, "missing battery save should leave RAM zeroed");

    // Truncated file: load available prefix, zero the rest.
    std::array<Byte, 100> prefix{};
    for (std::size_t i = 0; i < prefix.size(); ++i)
    {
        prefix[i] = static_cast<Byte>(i + 1u);
    }
    WriteRawFile(path, prefix);
    Cartridge truncatedCart = CartridgeFrom(rom);
    auto truncatedResult = truncatedCart.LoadBatteryRam(path.string());
    Check(truncatedResult.has_value(),
          "truncated battery save should load cleanly (min size)");
    truncatedCart.Write(0x0000, 0x0A);
    bool truncatedOk = true;
    for (std::size_t i = 0; i < 8192; ++i)
    {
        const Byte expected =
            i < prefix.size() ? prefix[i] : Byte{0};
        if (truncatedCart.ReadRam(static_cast<Word>(0xA000 + i)) != expected)
        {
            truncatedOk = false;
            break;
        }
    }
    Check(truncatedOk, "truncated battery save should load prefix and zero remainder");

    // Oversized file: extra trailing bytes are ignored.
    std::vector<Byte> oversized(8192 + 512);
    for (std::size_t i = 0; i < oversized.size(); ++i)
    {
        oversized[i] = static_cast<Byte>((i * 13u + 5u) & 0xFFu);
    }
    WriteRawFile(path, oversized);
    Cartridge oversizedCart = CartridgeFrom(rom);
    auto oversizedResult = oversizedCart.LoadBatteryRam(path.string());
    Check(oversizedResult.has_value(), "oversized battery save should load cleanly");
    oversizedCart.Write(0x0000, 0x0A);
    bool oversizedOk = true;
    for (std::size_t i = 0; i < 8192; ++i)
    {
        if (oversizedCart.ReadRam(static_cast<Word>(0xA000 + i)) != oversized[i])
        {
            oversizedOk = false;
            break;
        }
    }
    Check(oversizedOk, "oversized battery save should load the first 8192 bytes");

    // Non-battery cartridge rejects save operations cleanly.
    Cartridge noBattery = CartridgeFrom(
        BuildRom(0x8000, CartridgeType::RomOnly, 0, 0, "NOBATT"));
    auto noBatterySave = noBattery.SaveBatteryRam(path.string());
    Check(!noBatterySave.has_value(),
          "SaveBatteryRam on non-battery cartridge should return error");
    auto noBatteryLoad = noBattery.LoadBatteryRam(path.string());
    Check(!noBatteryLoad.has_value(),
          "LoadBatteryRam on non-battery cartridge should return error");

    RemoveSaveFiles(path);
}

void TestBatterySaveRoundTripMbc2()
{
    const auto path = TempPath("mbc2.sav");
    RemoveSaveFiles(path);
    auto rom = BuildRom(0x10000, CartridgeType::Mbc2Battery, 1, 0, "MBC2BATT");
    Cartridge original = CartridgeFrom(rom);
    Check(original.HasBattery(), "MBC2+BATTERY should report battery");
    Check(original.RamSize() == 512, "MBC2 should expose 512 nibbles");
    original.Write(0x0000, 0x0A);
    for (std::size_t i = 0; i < 512; ++i)
    {
        original.WriteRam(static_cast<Word>(0xA000 + i),
                          static_cast<Byte>((i * 3u + 1u) & 0x0Fu));
    }
    auto saveResult = original.SaveBatteryRam(path.string());
    Check(saveResult.has_value(), "MBC2 battery save should succeed");
    Check(std::filesystem::exists(path) &&
              std::filesystem::file_size(path) == 512,
          "MBC2 battery save should contain 512 nibble bytes");

    Cartridge loaded = CartridgeFrom(rom);
    auto loadResult = loaded.LoadBatteryRam(path.string());
    Check(loadResult.has_value(), "MBC2 battery load should succeed");
    loaded.Write(0x0000, 0x0A);
    bool allMatch = true;
    for (std::size_t i = 0; i < 512; ++i)
    {
        const Byte expected =
            static_cast<Byte>(0xF0u | ((i * 3u + 1u) & 0x0Fu));
        if (loaded.ReadRam(static_cast<Word>(0xA000 + i)) != expected ||
            loaded.ReadRam(static_cast<Word>(0xA000 + i + 512)) != expected)
        {
            allMatch = false;
            break;
        }
    }
    Check(allMatch, "MBC2 battery load should restore nibbles and mirroring");

    RemoveSaveFiles(path);
}

void TestBatterySavePokemonBlueWithRtcCompanion()
{
    const auto path = TempPath("pokemon.sav");
    RemoveSaveFiles(path);
    std::int64_t fakeNow = 1'700'000'000;
    Cartridge original = LoadRom("roms/Pokemon Blue.gb");
    Check(original.HasBattery(), "Pokemon Blue should have battery save");
    Check(original.HasRtc(), "Pokemon Blue should expose MBC3 RTC");
    original.SetRtcTimeSource([&fakeNow]() -> std::int64_t { return fakeNow; });
    original.Write(0x0000, 0x0A);
    for (Byte bank = 0; bank < 4; ++bank)
    {
        original.Write(0x4000, bank);
        original.WriteRam(0xA000, static_cast<Byte>(0x20 + bank));
        original.WriteRam(0xBFFF, static_cast<Byte>(0xC0 + bank));
    }
    original.Write(0x4000, 0x08);
    original.WriteRam(0xA000, 30); // Seconds
    original.Write(0x4000, 0x09);
    original.WriteRam(0xA000, 15); // Minutes
    original.Write(0x4000, 0x0A);
    original.WriteRam(0xA000, 12); // Hours
    original.Write(0x4000, 0x0B);
    original.WriteRam(0xA000, 0x10); // Day low
    original.Write(0x4000, 0x0C);
    original.WriteRam(0xA000, 0x00); // Day high

    auto saveResult = original.SaveBatteryRam(path.string());
    Check(saveResult.has_value(),
          saveResult ? "Pokemon battery save should succeed"
                     : std::format("Pokemon battery save failed: {}", saveResult.error()));
    Check(std::filesystem::exists(path) &&
              std::filesystem::file_size(path) == 32768,
          "Pokemon battery save should be 32768 bytes");
    const std::filesystem::path companion = path.string() + ".rtc";
    Check(std::filesystem::exists(companion),
          "MBC3 battery save should create RTC companion file");

    // Reload after 3661 wall-clock seconds while powered off.
    fakeNow += 3661;
    Cartridge reloaded = LoadRom("roms/Pokemon Blue.gb");
    reloaded.SetRtcTimeSource([&fakeNow]() -> std::int64_t { return fakeNow; });
    auto loadResult = reloaded.LoadBatteryRam(path.string());
    Check(loadResult.has_value(),
          loadResult ? "Pokemon battery load should succeed"
                     : std::format("Pokemon battery load failed: {}", loadResult.error()));
    reloaded.Write(0x0000, 0x0A);
    reloaded.Write(0x4000, 0x02);
    Check(reloaded.ReadRam(0xA000) == 0x22 && reloaded.ReadRam(0xBFFF) == 0xC2,
          "Pokemon battery load should restore bank 2 RAM");
    reloaded.Write(0x4000, 0x01);
    Check(reloaded.ReadRam(0xA000) == 0x21 && reloaded.ReadRam(0xBFFF) == 0xC1,
          "Pokemon battery load should restore bank 1 RAM");
    reloaded.Write(0x4000, 0x08);
    reloaded.Write(0x6000, 0x00);
    reloaded.Write(0x6000, 0x01);
    auto readRtc = [&reloaded](Byte reg) -> Byte {
        reloaded.Write(0x4000, reg);
        return reloaded.ReadRam(0xA000);
    };
    Check(readRtc(0x08) == 31 && readRtc(0x09) == 16 &&
              readRtc(0x0A) == 13 && readRtc(0x0B) == 0x10 &&
              readRtc(0x0C) == 0x00,
          "Pokemon RTC companion should preserve wall-clock base across power off");

    RemoveSaveFiles(path);
}

} // namespace

int main()
{
    TestTetrisFrame600RoundTrip();
    TestTetrisMidFrameGameplayState();
    TestTetrisRoundTripIntermissionToGameplay();
    TestCartridgeBankSwitchRamTimerJoypadState();
    TestPokemonBlueStateWithMbc3RamAndRtc();
    TestStateValidationAndAtomicity();
    TestBatterySupportFlags();
    TestBatterySaveRoundTripMbc1();
    TestBatterySaveRoundTripMbc2();
    TestBatterySavePokemonBlueWithRtcCompanion();

    if (gFailures != 0)
    {
        std::println(stderr, "{} state test check(s) failed", gFailures);
        return EXIT_FAILURE;
    }
    std::println("All state tests passed");
    return EXIT_SUCCESS;
}
