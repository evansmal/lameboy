#include "bootrom.hpp"
#include "cartridge.hpp"
#include "system.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
int gFailures = 0;

void ReportFailure(const char *file, int line, const char *expression)
{
    std::println(stderr, "{}:{}: CHECK failed: {}", file, line, expression);
    ++gFailures;
}

template <typename A, typename B>
void CheckEqual(const A &actual, const B &expected, const char *actualExpr,
                const char *expectedExpr, int line)
{
    if (!std::cmp_equal(actual, expected))
    {
        std::println(stderr,
                     "{}:{}: CHECK_EQ failed: {} != {} (actual={}, expected={})",
                     __FILE__, line, actualExpr, expectedExpr,
                     static_cast<long long>(actual),
                     static_cast<long long>(expected));
        ++gFailures;
    }
}

#define CHECK(cond)                                                   \
    do                                                                \
    {                                                                 \
        if (!(cond))                                                  \
        {                                                             \
            ::ReportFailure(__FILE__, __LINE__, #cond);               \
        }                                                             \
    } while (false)

#define CHECK_EQ(actual, expected)                                    \
    do                                                                \
    {                                                                 \
        const auto checkActual = (actual);                            \
        const auto checkExpected = (expected);                        \
        ::CheckEqual(checkActual, checkExpected, #actual, #expected,  \
                     __LINE__);                                       \
    } while (false)

Cartridge ExpectCartridge(std::expected<Cartridge, std::string> result,
                          const char *expression, int line)
{
    if (!result)
    {
        std::println(stderr, "{}:{}: expected success from {} but got error: {}",
                     __FILE__, line, expression, result.error());
        ++gFailures;
        return Cartridge{};
    }
    return std::move(*result);
}

#define CartridgeOk(...) \
    ::ExpectCartridge(__VA_ARGS__, #__VA_ARGS__, __LINE__)

std::vector<Byte> BuildRom(std::size_t size, CartridgeType type, Byte ramCode = 0)
{
    std::vector<Byte> rom(size, 0x00);
    rom[0x0147] = std::to_underlying(type);
    rom[0x0148] = 0;
    rom[0x0149] = ramCode;
    return rom;
}

void TestBootRomLoader()
{
    std::array<Byte, 0x100> pattern{};
    for (std::size_t i = 0; i < pattern.size(); ++i)
    {
        pattern[i] = static_cast<Byte>(i ^ 0x5A);
    }

    auto parsed = BootRomFromBytes(pattern);
    CHECK(parsed.has_value());
    if (parsed)
    {
        CHECK(*parsed == pattern);
    }

    for (const std::size_t size : {std::size_t{0}, std::size_t{1}, std::size_t{255},
                                   std::size_t{257}, std::size_t{512}})
    {
        const std::vector<Byte> bytes(size, 0x00);
        auto result = BootRomFromBytes(bytes);
        CHECK(!result.has_value());
        if (!result)
        {
            CHECK(result.error().find("256") != std::string::npos);
            CHECK(result.error().find(std::to_string(size)) != std::string::npos);
        }
    }

    auto missingResult =
        LoadBootRom("/nonexistent/lameboy/definitely_missing_boot.bin");
    CHECK(!missingResult.has_value());
    if (!missingResult)
    {
        CHECK(missingResult.error().find("Could not open") != std::string::npos);
        CHECK(missingResult.error().find("missing_boot.bin") != std::string::npos);
    }

    const std::filesystem::path tempDir = std::filesystem::temp_directory_path();
    const auto shortPath = tempDir / "lameboy_bootrom_test_short.bin";
    {
        std::ofstream out{shortPath, std::ios::binary};
        std::array<Byte, 255> shortData{};
        out.write(reinterpret_cast<const char *>(shortData.data()),
                  static_cast<std::streamsize>(shortData.size()));
    }
    auto shortResult = LoadBootRom(shortPath.string());
    CHECK(!shortResult.has_value());
    if (!shortResult)
    {
        CHECK(shortResult.error().find("256") != std::string::npos);
        CHECK(shortResult.error().find("255") != std::string::npos);
    }
    std::filesystem::remove(shortPath);

    const auto validPath = tempDir / "lameboy_bootrom_test_valid.bin";
    {
        std::ofstream out{validPath, std::ios::binary};
        out.write(reinterpret_cast<const char *>(pattern.data()),
                  static_cast<std::streamsize>(pattern.size()));
    }
    auto validResult = LoadBootRom(validPath.string());
    CHECK(validResult.has_value());
    if (validResult)
    {
        CHECK(*validResult == pattern);
    }
    std::filesystem::remove(validPath);
}

void TestNoBootRomStartup()
{
    auto rom = BuildRom(0x8000, CartridgeType::RomOnly);
    rom[0x0000] = 0x11;
    rom[0x0001] = 0x22;
    rom[0x00FF] = 0x33;
    rom[0x0100] = 0x00;
    Cartridge cartridge =
        CartridgeOk(Cartridge::FromBytes(std::move(rom)));
    System system(std::move(cartridge));

    CHECK(!system.HasBootRom());
    CHECK(!system.BootRomEnabled());

    const CPU &cpu = system.GetCPU();
    CHECK_EQ(cpu.registers.pc, 0x0100);
    CHECK_EQ(cpu.registers.sp, 0xFFFE);
    CHECK_EQ(cpu.registers.a, 0x01);
    CHECK_EQ(cpu.registers.f, 0xB0);
    CHECK_EQ(cpu.registers.b, 0x00);
    CHECK_EQ(cpu.registers.c, 0x13);
    CHECK_EQ(cpu.registers.d, 0x00);
    CHECK_EQ(cpu.registers.e, 0xD8);
    CHECK_EQ(cpu.registers.h, 0x01);
    CHECK_EQ(cpu.registers.l, 0x4D);
    CHECK(!cpu.ime);
    CHECK(!cpu.halted);
    CHECK(!cpu.stopped);

    Bus &bus = system.GetBus();
    PPU &ppu = bus.GetPPU();
    CHECK(ppu.LcdEnabled());
    CHECK_EQ(ppu.Lcdc(), 0x91);
    CHECK_EQ(ppu.ReadRegister(0xFF41), 0x82);
    CHECK_EQ(ppu.ReadRegister(0xFF47), 0xFC);
    CHECK_EQ(ppu.ReadRegister(0xFF48), 0xFF);
    CHECK_EQ(ppu.ReadRegister(0xFF49), 0xFF);
    CHECK_EQ(ppu.Ly(), 0);
    CHECK_EQ(ppu.Mode(), 2);

    CHECK_EQ(bus.Read(0xFF00), 0xCF);
    CHECK_EQ(bus.Read(0xFF02), 0x7E);
    CHECK_EQ(bus.Read(0xFF04), 0xAB);
    CHECK_EQ(bus.Read(0xFF0F), 0xE1);
    CHECK_EQ(bus.Read(0xFF26), 0xF1);
    CHECK_EQ(bus.Read(0xFF46), 0xFF);
    CHECK_EQ(bus.Read(0xFF50), 0xFF);
    CHECK_EQ(bus.Read(0x0000), 0x11);
    CHECK_EQ(bus.Read(0x0001), 0x22);
    CHECK_EQ(bus.Read(0x00FF), 0x33);

    // Reset without a boot ROM keeps the post-boot start state.
    system.Reset();
    CHECK_EQ(system.GetCPU().registers.pc, 0x0100);
    CHECK_EQ(system.GetCPU().registers.sp, 0xFFFE);
    CHECK_EQ(system.GetCPU().registers.a, 0x01);
    CHECK(system.GetPPU().LcdEnabled());
    CHECK(!system.BootRomEnabled());
}

void TestBootRomExecution()
{
    BootRom boot{};
    boot.fill(0x00);
    // 0x0000: LD A,0x11
    boot[0] = 0x3E;
    boot[1] = 0x11;
    // 0x0002: LD (0xC000),A
    boot[2] = 0xEA;
    boot[3] = 0x00;
    boot[4] = 0xC0;
    // 0x0005: JP 0x00FC
    boot[5] = 0xC3;
    boot[6] = 0xFC;
    boot[7] = 0x00;
    // 0x00FC: LD A,0x01
    boot[0xFC] = 0x3E;
    boot[0xFD] = 0x01;
    // 0x00FE: LDH (0x50),A (falls through to cartridge entry at 0x0100)
    boot[0xFE] = 0xE0;
    boot[0xFF] = 0x50;

    auto rom = BuildRom(0x8000, CartridgeType::RomOnly);
    rom[0x0000] = 0xC9; // RET marker at cartridge 0x0000.
    rom[0x0002] = 0x77;
    rom[0x00FF] = 0xA5;
    // 0x0100: LD A,0x42; LD (0xC000),A; JR -2 (self loop)
    rom[0x0100] = 0x3E;
    rom[0x0101] = 0x42;
    rom[0x0102] = 0xEA;
    rom[0x0103] = 0x00;
    rom[0x0104] = 0xC0;
    rom[0x0105] = 0x18;
    rom[0x0106] = 0xFE;
    Cartridge cartridge =
        CartridgeOk(Cartridge::FromBytes(std::move(rom)));
    System system(std::move(cartridge), boot);

    CHECK(system.HasBootRom());
    CHECK(system.BootRomEnabled());

    CPU &cpu = system.GetCPU();
    CHECK_EQ(cpu.registers.pc, 0x0000);
    CHECK_EQ(cpu.registers.sp, 0x0000);
    CHECK_EQ(cpu.registers.a, 0x00);
    CHECK_EQ(cpu.registers.f, 0x00);
    CHECK_EQ(cpu.registers.b, 0x00);
    CHECK_EQ(cpu.registers.c, 0x00);
    CHECK_EQ(cpu.registers.d, 0x00);
    CHECK_EQ(cpu.registers.e, 0x00);
    CHECK_EQ(cpu.registers.h, 0x00);
    CHECK_EQ(cpu.registers.l, 0x00);
    CHECK(!cpu.ime);
    CHECK(!cpu.halted);
    CHECK(!cpu.stopped);

    PPU &ppu = system.GetBus().GetPPU();
    CHECK(!ppu.LcdEnabled());
    CHECK_EQ(ppu.Lcdc(), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF41), 0x80);
    CHECK_EQ(ppu.ReadRegister(0xFF42), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF43), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF44), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF47), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF48), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF49), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF4A), 0x00);
    CHECK_EQ(ppu.ReadRegister(0xFF4B), 0x00);
    CHECK_EQ(ppu.Ly(), 0);
    CHECK_EQ(ppu.Mode(), 0);
    CHECK(std::ranges::all_of(ppu.GetFramebuffer(),
                              [](Byte pixel) noexcept { return pixel == 0; }));

    Bus &bus = system.GetBus();
    CHECK_EQ(bus.Read(0xFF00), 0xFF);
    CHECK_EQ(bus.Read(0xFF04), 0x00);
    CHECK_EQ(bus.Read(0xFF05), 0x00);
    CHECK_EQ(bus.Read(0xFF06), 0x00);
    CHECK_EQ(bus.Read(0xFF07), 0xF8);
    CHECK_EQ(bus.Read(0xFF50), 0x00);

    // Boot ROM overrides only 0x0000-0x00FF; cartridge ROM is visible after.
    CHECK_EQ(bus.Read(0x0000), 0x3E);
    CHECK_EQ(bus.Read(0x0002), 0xEA);
    CHECK_EQ(bus.Read(0x00FF), 0x50);
    CHECK_EQ(bus.Read(0x0100), 0x3E);

    // LD A,0x11.
    CHECK_EQ(system.Step(), 8u);
    CHECK_EQ(cpu.registers.pc, 0x0002);
    CHECK_EQ(cpu.registers.a, 0x11);
    CHECK(system.BootRomEnabled());

    // LD (0xC000),A.
    CHECK_EQ(system.Step(), 16u);
    CHECK_EQ(cpu.registers.pc, 0x0005);
    CHECK_EQ(bus.Read(0xC000), 0x11);

    // JP 0x00FC (still inside the boot ROM).
    CHECK_EQ(system.Step(), 16u);
    CHECK_EQ(cpu.registers.pc, 0x00FC);
    CHECK(system.BootRomEnabled());

    // LD A,0x01.
    CHECK_EQ(system.Step(), 8u);
    CHECK_EQ(cpu.registers.pc, 0x00FE);
    CHECK_EQ(cpu.registers.a, 0x01);

    // LDH (0x50),A disables the boot ROM mapping and falls into 0x0100.
    CHECK_EQ(system.Step(), 12u);
    CHECK_EQ(cpu.registers.pc, 0x0100);
    CHECK(!system.BootRomEnabled());
    CHECK_EQ(bus.Read(0xFF50), 0xFF);
    CHECK_EQ(bus.Read(0x0000), 0xC9);
    CHECK_EQ(bus.Read(0x0002), 0x77);
    CHECK_EQ(bus.Read(0x00FF), 0xA5);

    // Cartridge entry at 0x0100 executes.
    CHECK_EQ(system.Step(), 8u);
    CHECK_EQ(cpu.registers.pc, 0x0102);
    CHECK_EQ(cpu.registers.a, 0x42);
    CHECK_EQ(system.Step(), 16u);
    CHECK_EQ(cpu.registers.pc, 0x0105);
    CHECK_EQ(bus.Read(0xC000), 0x42);
    CHECK_EQ(system.Step(), 12u);
    CHECK_EQ(cpu.registers.pc, 0x0105);

    // Writing any value (including 0x00) to FF50 disables the boot ROM.
    auto secondRom = BuildRom(0x8000, CartridgeType::RomOnly);
    secondRom[0x0000] = 0xC9;
    Cartridge secondCartridge =
        CartridgeOk(Cartridge::FromBytes(std::move(secondRom)));
    System second(std::move(secondCartridge), boot);
    CHECK(second.BootRomEnabled());
    second.GetBus().Write(0xFF50, 0x00);
    CHECK(!second.BootRomEnabled());
    CHECK_EQ(second.GetBus().Read(0xFF50), 0xFF);
    CHECK_EQ(second.GetBus().Read(0x0000), 0xC9);

    // Reset with a boot ROM restores pre-boot state and re-enables it.
    system.Reset();
    CHECK(system.BootRomEnabled());
    CHECK_EQ(cpu.registers.pc, 0x0000);
    CHECK_EQ(cpu.registers.sp, 0x0000);
    CHECK_EQ(cpu.registers.a, 0x00);
    CHECK_EQ(cpu.registers.f, 0x00);
    CHECK(!ppu.LcdEnabled());
    CHECK_EQ(ppu.Lcdc(), 0x00);
    CHECK_EQ(bus.Read(0x0000), 0x3E);
    CHECK_EQ(bus.Read(0xFF50), 0x00);
    CHECK_EQ(bus.Read(0xC000), 0x00);
    CHECK_EQ(system.Step(), 8u);
    CHECK_EQ(cpu.registers.pc, 0x0002);
    CHECK_EQ(cpu.registers.a, 0x11);
}

void TestBootRomWritesReachMbc2()
{
    BootRom boot{};
    boot.fill(0x00);
    // 0x0000: LD A,0x0A
    boot[0] = 0x3E;
    boot[1] = 0x0A;
    // 0x0002: LD (0x0000),A (MBC2 RAM enable while boot ROM is mapped).
    boot[2] = 0xEA;
    boot[3] = 0x00;
    boot[4] = 0x00;
    // 0x0005: LD A,0x02
    boot[5] = 0x3E;
    boot[6] = 0x02;
    // 0x0007: LD (0x0100),A (MBC2 bank select: address bit 8 set).
    boot[7] = 0xEA;
    boot[8] = 0x00;
    boot[9] = 0x01;
    // 0x000A: LD A,0x01
    boot[10] = 0x3E;
    boot[11] = 0x01;
    // 0x000C: LDH (0x50),A
    boot[12] = 0xE0;
    boot[13] = 0x50;
    // 0x000E: JR -2 (self loop)
    boot[14] = 0x18;
    boot[15] = 0xFE;

    auto rom = BuildRom(0x10000, CartridgeType::Mbc2);
    for (std::size_t bank = 1; bank < 4; ++bank)
    {
        std::fill(rom.begin() + static_cast<std::ptrdiff_t>(bank * 0x4000),
                  rom.begin() + static_cast<std::ptrdiff_t>((bank + 1) * 0x4000),
                  static_cast<Byte>(0x10 + bank));
    }
    rom[0x0000] = 0xC9;
    Cartridge cartridge =
        CartridgeOk(Cartridge::FromBytes(std::move(rom)));
    System system(std::move(cartridge), boot);
    Bus &bus = system.GetBus();

    CHECK_EQ(bus.Read(0x0000), 0x3E);
    CHECK_EQ(bus.GetCartridge().ReadRam(0xA000), 0xFF);

    // LD A,0x0A
    CHECK_EQ(system.Step(), 8u);
    CHECK_EQ(system.GetCPU().registers.a, 0x0A);
    // LD (0x0000),A reaches the MBC2 RAM enable latch.
    CHECK_EQ(system.Step(), 16u);
    CHECK_EQ(bus.GetCartridge().ReadRam(0xA000), 0xF0);

    // LD A,0x02
    CHECK_EQ(system.Step(), 8u);
    // LD (0x0100),A selects MBC2 ROM bank 2.
    CHECK_EQ(system.Step(), 16u);
    CHECK_EQ(bus.Read(0x4000), 0x12);

    // LD A,0x01; LDH (0x50),A disables the boot ROM.
    CHECK_EQ(system.Step(), 8u);
    CHECK_EQ(system.Step(), 12u);
    CHECK(!system.BootRomEnabled());
    CHECK_EQ(bus.Read(0x0000), 0xC9);
    CHECK_EQ(bus.Read(0x4000), 0x12);

    bus.Write(0xA000, 0xAB);
    CHECK_EQ(bus.Read(0xA000), 0xFB);
}

} // namespace

int main()
{
    TestBootRomLoader();
    TestNoBootRomStartup();
    TestBootRomExecution();
    TestBootRomWritesReachMbc2();

    if (gFailures > 0)
    {
        std::println(stderr, "{} boot ROM test check(s) failed.", gFailures);
        return EXIT_FAILURE;
    }
    std::println("All boot ROM tests passed.");
    return EXIT_SUCCESS;
}
