#include "cartridge.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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

void CheckEqualString(const std::string &actual, const std::string &expected,
                      const char *actualExpr, const char *expectedExpr, int line)
{
    if (actual != expected)
    {
        std::println(stderr,
                     "{}:{}: CHECK_EQ failed: {} != {} (actual=\"{}\", expected=\"{}\")",
                     __FILE__, line, actualExpr, expectedExpr, actual, expected);
        ++gFailures;
    }
}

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

#define CHECK_EQ_STR(actual, expected)                                \
    do                                                                \
    {                                                                 \
        const std::string checkActual = (actual);                     \
        const std::string checkExpected = (expected);                 \
        ::CheckEqualString(checkActual, checkExpected, #actual,       \
                           #expected, __LINE__);                      \
    } while (false)

#define FromBytesOk(...) \
    ::ExpectCartridge(Cartridge::FromBytes(__VA_ARGS__), #__VA_ARGS__, __LINE__)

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
    if (bank < 256)
    {
        return static_cast<Byte>(bank);
    }
    // Keep banks >= 256 distinguishable from their low-byte counterparts.
    return static_cast<Byte>(((bank - 256) & 0xFFu) ^ 0xFFu);
}

std::vector<Byte> BuildRom(std::size_t size, CartridgeType type, Byte romCode,
                           Byte ramCode, const std::string &title = "TEST",
                           bool validChecksum = true)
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

    const Byte checksum = ComputeChecksum(rom);
    rom[0x014D] = validChecksum ? checksum : static_cast<Byte>(checksum ^ 0xFF);
    return rom;
}

bool Contains(const std::string &haystack, const std::string &needle)
{
    return haystack.find(needle) != std::string::npos;
}

void SelectBank(Cartridge &cart, Byte low, Byte high)
{
    cart.Write(0x2000, low);
    cart.Write(0x4000, high);
}

void TestValidationAndLoading()
{
    for (const std::size_t size : {std::size_t{0}, std::size_t{1}, std::size_t{0x100},
                                   std::size_t{0x14F}})
    {
        auto result = Cartridge::FromBytes(std::vector<Byte>(size, 0));
        CHECK(!result.has_value());
        if (!result)
        {
            CHECK(!result.error().empty());
            CHECK(Contains(result.error(), "too small"));
            CHECK(Contains(result.error(), std::to_string(size)));
        }
    }

    auto missingResult =
        Cartridge::Load("/nonexistent/lameboy/definitely_missing.gb");
    CHECK(!missingResult.has_value());
    if (!missingResult)
    {
        CHECK(Contains(missingResult.error(), "Could not open"));
        CHECK(Contains(missingResult.error(), "definitely_missing.gb"));
    }

    auto emptyPathResult = Cartridge::Load("");
    CHECK(!emptyPathResult.has_value());
    if (!emptyPathResult)
    {
        CHECK(Contains(emptyPathResult.error(), "Could not open"));
    }

    const std::filesystem::path tempDir = std::filesystem::temp_directory_path();
    const auto emptyPath = tempDir / "lameboy_cartridge_test_empty.gb";
    {
        std::ofstream out{emptyPath, std::ios::binary};
        CHECK(out.good());
    }
    auto emptyFileResult = Cartridge::Load(emptyPath.string());
    CHECK(!emptyFileResult.has_value());
    if (!emptyFileResult)
    {
        CHECK(Contains(emptyFileResult.error(), "empty"));
    }
    std::filesystem::remove(emptyPath);

    const auto shortPath = tempDir / "lameboy_cartridge_test_short.gb";
    {
        std::ofstream out{shortPath, std::ios::binary};
        const std::array<Byte, 8> shortData{};
        out.write(reinterpret_cast<const char *>(shortData.data()),
                  static_cast<std::streamsize>(shortData.size()));
    }
    auto shortFileResult = Cartridge::Load(shortPath.string());
    CHECK(!shortFileResult.has_value());
    if (!shortFileResult)
    {
        CHECK(Contains(shortFileResult.error(), "too small"));
    }
    std::filesystem::remove(shortPath);

    const auto validPath = tempDir / "lameboy_cartridge_test_valid.gb";
    const auto validRom = BuildRom(0x8000, CartridgeType::RomOnly, 0, 0, "LOADTEST");
    {
        std::ofstream out{validPath, std::ios::binary};
        out.write(reinterpret_cast<const char *>(validRom.data()),
                  static_cast<std::streamsize>(validRom.size()));
    }
    auto loadedResult = Cartridge::Load(validPath.string());
    CHECK(loadedResult.has_value());
    if (loadedResult)
    {
        CHECK_EQ_STR(loadedResult->Title(), "LOADTEST");
        CHECK_EQ(loadedResult->RomSize(), 0x8000);
    }
    std::filesystem::remove(validPath);

    // Default-constructed (empty) cartridge must never crash.
    Cartridge empty;
    CHECK_EQ(empty.Read(0x0000), 0xFF);
    CHECK_EQ(empty.Read(0x7FFF), 0xFF);
    CHECK_EQ(empty.Read(0x8000), 0xFF);
    CHECK_EQ(empty.ReadRam(0xA000), 0xFF);
    CHECK_EQ(empty.RamSize(), 0);
    empty.Write(0x0000, 0x0A);
    empty.Write(0x2000, 0x02);
    empty.WriteRam(0xA000, 0x12);
    CHECK_EQ(empty.ReadRam(0xA000), 0xFF);
    CHECK(!empty.GetInfo().empty());
}

void TestHeaderParsingAndInfo()
{
    const std::string title = std::string("TESTGAME") + std::string(4, '\0') +
                              std::string(4, ' ');
    auto rom = BuildRom(0x8000, CartridgeType::RomOnly, 0, 0, title);
    const std::vector<Byte> originalHeader = rom;

    Cartridge cart = FromBytesOk(rom);
    CHECK_EQ_STR(cart.Title(), "TESTGAME");
    CHECK_EQ(static_cast<Byte>(cart.Type()), 0x00);
    CHECK_EQ(cart.RomSize(), 0x8000);
    CHECK_EQ(cart.RamSize(), 0);
    CHECK_EQ(static_cast<unsigned int>(cart.Checksum().computed),
             static_cast<unsigned int>(ComputeChecksum(originalHeader)));
    CHECK_EQ(static_cast<unsigned int>(cart.Checksum().actual),
             static_cast<unsigned int>(originalHeader[0x014D]));
    CHECK(cart.Checksum().Passed());

    const std::string info = cart.GetInfo();
    CHECK(Contains(info, "TESTGAME"));
    CHECK(Contains(info, "ROM ONLY"));
    CHECK(Contains(info, "0x00"));
    CHECK(Contains(info, "PASS"));
    CHECK(Contains(info, "32768"));
    CHECK(Contains(info, "0 bytes"));
    CHECK(info.find('\0') == std::string::npos);
    CHECK(std::count(info.begin(), info.end(), '\n') >= 4);

    // Corrupted checksum must fail and be reported.
    auto badRom = BuildRom(0x8000, CartridgeType::RomOnly, 0, 0, "BADSUM", false);
    Cartridge badCart = FromBytesOk(std::move(badRom));
    CHECK(!badCart.Checksum().Passed());
    CHECK(Contains(badCart.GetInfo(), "FAIL"));

    // Nonprintable title bytes must not leak into GetInfo.
    std::string oddTitle = "BAD";
    oddTitle.push_back('\x01');
    oddTitle += "TITLE";
    auto oddRom = BuildRom(0x8000, CartridgeType::RomOnly, 0, 0, oddTitle);
    Cartridge oddCart = FromBytesOk(std::move(oddRom));
    const std::string oddInfo = oddCart.GetInfo();
    CHECK(Contains(oddInfo, "BAD?TITLE"));
    for (const char ch : oddInfo)
    {
        CHECK(static_cast<unsigned char>(ch) >= 0x20 ||
              ch == '\n'); // Printable ASCII and newlines only.
    }

    // Short input (< one 16 KiB bank) is padded and normalized to 32 KiB.
    auto shortRom = std::vector<Byte>(0x0150, 0x00);
    WriteTitle(shortRom, "SHORT");
    shortRom[0x0147] = 0x00;
    shortRom[0x0148] = 0;
    shortRom[0x0149] = 0;
    shortRom[0x014D] = ComputeChecksum(shortRom);
    Cartridge shortCart = FromBytesOk(std::move(shortRom));
    CHECK_EQ(shortCart.RomSize(), 0x8000);
    CHECK_EQ(shortCart.Read(0x2000), 0xFF);
    CHECK_EQ(shortCart.Read(0x7FFF), 0xFF);

    // Non-multiple file size keeps padded bytes (0xFF) in the extra bank.
    auto oddSizeRom = BuildRom(0x8001, CartridgeType::RomOnly, 0, 0, "ODDSIZE");
    CHECK_EQ(oddSizeRom.back(), 0x02); // Byte 0x8000 falls in bank 2.
    Cartridge oddSizeCart = FromBytesOk(std::move(oddSizeRom));
    CHECK_EQ(oddSizeCart.RomSize(), 0xC000); // Padded to 3 banks, > declared 2.
    CHECK_EQ(oddSizeCart.Read(0x7FFF), 0x01);

    // Declared ROM size larger than supplied file is padded with 0xFF.
    auto tinyWithBigHeader = BuildRom(0x8000, CartridgeType::Mbc1, 5, 0, "BIGHEADER");
    Cartridge bigHeaderCart = FromBytesOk(std::move(tinyWithBigHeader));
    CHECK_EQ(bigHeaderCart.RomSize(), 1u << 20);
    CHECK_EQ(bigHeaderCart.Read(0x4000), 0x01);
    // Bank 2 and beyond are declared but absent in the file -> padded 0xFF.
    SelectBank(bigHeaderCart, 2, 0);
    CHECK_EQ(bigHeaderCart.Read(0x4000), 0xFF);

    // ROM size code mapping.
    struct RomSizeCase
    {
        Byte code;
        std::size_t expected;
    };
    for (const auto &[code, expected] :
         std::vector<RomSizeCase>{{0, 0x8000}, {1, 0x10000}, {5, 1u << 20}})
    {
        auto sizeRom = BuildRom(0x8000, CartridgeType::Mbc1, code, 0, "SIZE");
        Cartridge sizeCart = FromBytesOk(std::move(sizeRom));
        CHECK_EQ(sizeCart.RomSize(), expected);
    }

    // RAM size code mapping.
    const std::vector<std::pair<Byte, std::size_t>> ramCases = {
        {0, 0}, {1, 2048}, {2, 8192}, {3, 32768}, {4, 131072}, {5, 65536}};
    for (const auto &[code, expected] : ramCases)
    {
        auto ramRom = BuildRom(0x8000, CartridgeType::Mbc1Ram, 1, code, "RAMSIZE");
        Cartridge ramCart = FromBytesOk(std::move(ramRom));
        CHECK_EQ(ramCart.RamSize(), expected);
    }

    // Type with RAM but header RAM code 0 keeps zero RAM.
    auto noRamRom = BuildRom(0x8000, CartridgeType::Mbc1Ram, 1, 0, "NORAM");
    Cartridge noRamCart = FromBytesOk(std::move(noRamRom));
    CHECK_EQ(noRamCart.RamSize(), 0);
    noRamCart.Write(0x0000, 0x0A);
    CHECK_EQ(noRamCart.ReadRam(0xA000), 0xFF);
}

void TestRomOnly()
{
    auto rom = BuildRom(0x10000, CartridgeType::RomOnly, 1, 0, "ROMONLY");
    Cartridge cart = FromBytesOk(std::move(rom));

    CHECK_EQ(cart.Read(0x0100), kBank0Fill);
    CHECK_EQ(cart.Read(0x4000), 0x01);
    CHECK_EQ(cart.Read(0x7FFF), 0x01);

    // Writes in the ROM window are ignored (no banking for ROM-only).
    cart.Write(0x2000, 0x02);
    cart.Write(0x4000, 0x01);
    cart.Write(0x6000, 0x01);
    cart.Write(0x0000, 0x0A);
    CHECK_EQ(cart.Read(0x4000), 0x01);

    // Out-of-window accesses are safe.
    CHECK_EQ(cart.Read(0x8000), 0xFF);
    CHECK_EQ(cart.Read(0xFFFF), 0xFF);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    CHECK_EQ(cart.ReadRam(0x9FFF), 0xFF);
    CHECK_EQ(cart.ReadRam(0xC000), 0xFF);
    cart.WriteRam(0xA000, 0x55);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);

    // ROM+RAM (0x08): RAM exposed directly when header declares it.
    auto ramRom = BuildRom(0x8000, CartridgeType::RomRam, 0, 2, "ROMRAM");
    Cartridge ramCart = FromBytesOk(std::move(ramRom));
    CHECK_EQ(ramCart.RamSize(), 8192);
    ramCart.WriteRam(0xA000, 0x42);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x42);
    ramCart.WriteRam(0xBFFF, 0x99);
    CHECK_EQ(ramCart.ReadRam(0xBFFF), 0x99);
    CHECK_EQ(ramCart.ReadRam(0x9FFF), 0xFF);
    CHECK_EQ(ramCart.ReadRam(0xC000), 0xFF);
    // ROM-only writes must not disturb RAM.
    ramCart.Write(0x0000, 0x00);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x42);
    // Out-of-range RAM writes are ignored.
    ramCart.WriteRam(0x9FFF, 0x12);
    ramCart.WriteRam(0xC000, 0x12);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x42);

    // ROM+RAM+BATTERY (0x09) behaves the same for RAM access.
    auto battRom = BuildRom(0x8000, CartridgeType::RomRamBattery, 0, 2, "ROMRAMB");
    Cartridge battCart = FromBytesOk(std::move(battRom));
    battCart.WriteRam(0xBFFF, 0xAB);
    CHECK_EQ(battCart.ReadRam(0xBFFF), 0xAB);

    // ROM-only with header RAM code set exposes no RAM.
    auto oddRom = BuildRom(0x8000, CartridgeType::RomOnly, 0, 2, "ROMNOSRAM");
    Cartridge oddCart = FromBytesOk(std::move(oddRom));
    oddCart.WriteRam(0xA000, 0x11);
    CHECK_EQ(oddCart.ReadRam(0xA000), 0xFF);
}

void TestMbc1RomBanking()
{
    // 64 KiB = 4 banks.
    auto rom = BuildRom(0x10000, CartridgeType::Mbc1, 1, 0, "MBC1ROM");
    Cartridge cart = FromBytesOk(std::move(rom));

    CHECK_EQ(cart.Read(0x0100), kBank0Fill);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));

    cart.Write(0x2000, 1);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));
    cart.Write(0x2000, 2);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));
    CHECK_EQ(cart.Read(0x7FFF), ExpectedBankByte(2));
    cart.Write(0x2000, 3);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(3));
    CHECK_EQ(cart.Read(0x7FFF), ExpectedBankByte(3));

    // Bank 0 write maps to bank 1 in the switchable window.
    cart.Write(0x2000, 0);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));
    // Upper bits of low register are ignored.
    cart.Write(0x2000, 0xE2);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));
    // Fixed lower window is always bank 0 in mode 0.
    CHECK_EQ(cart.Read(0x0100), kBank0Fill);

    // Out-of-window writes do not affect banking.
    cart.Write(0x2000, 2);
    cart.Write(0x8000, 3);
    cart.Write(0xFFFF, 3);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));

    // Masking happens after the 0-bank increment, so a bank number that
    // wraps to 0 selects bank 0 (not bank 1).
    cart.Write(0x2000, 4);
    CHECK_EQ(cart.Read(0x4000), kBank0Fill);
    cart.Write(0x2000, 5);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));
    cart.Write(0x2000, 1);

    // 1 MiB = 64 banks: high bits and masking.
    auto rom1m = BuildRom(1u << 20, CartridgeType::Mbc1, 5, 0, "MBC1ONE");
    Cartridge cart1m = FromBytesOk(std::move(rom1m));
    SelectBank(cart1m, 2, 1); // bank 0x22 = 34
    CHECK_EQ(cart1m.Read(0x4000), ExpectedBankByte(34));
    CHECK_EQ(cart1m.Read(0x7FFF), ExpectedBankByte(34));
    SelectBank(cart1m, 1, 3); // bank 0x61 = 97, masked to 33
    CHECK_EQ(cart1m.Read(0x4000), ExpectedBankByte(33));
    SelectBank(cart1m, 0, 2); // 0x40 -> 0x41 = 65 masked to 1
    CHECK_EQ(cart1m.Read(0x4000), ExpectedBankByte(1));
    SelectBank(cart1m, 0, 0); // 0 -> 1
    CHECK_EQ(cart1m.Read(0x4000), ExpectedBankByte(1));

    // Mode 1 fixed window uses high bank bits (64-bank ROM: high 2 masks to 0).
    cart1m.Write(0x6000, 0x01);
    SelectBank(cart1m, 2, 1);
    CHECK_EQ(cart1m.Read(0x0100), ExpectedBankByte(32));
    SelectBank(cart1m, 2, 2);
    CHECK_EQ(cart1m.Read(0x0100), ExpectedBankByte(0));
    cart1m.Write(0x6000, 0x00);
    CHECK_EQ(cart1m.Read(0x0100), ExpectedBankByte(0));

    // 2 MiB = 128 banks: low-5-zero increment rule 0x20/0x40/0x60.
    auto rom2m = BuildRom(2u << 20, CartridgeType::Mbc1, 6, 0, "MBC1TWO");
    Cartridge cart2m = FromBytesOk(std::move(rom2m));
    SelectBank(cart2m, 0, 1); // 0x20 -> 0x21 = 33
    CHECK_EQ(cart2m.Read(0x4000), ExpectedBankByte(33));
    SelectBank(cart2m, 0, 2); // 0x40 -> 0x41 = 65
    CHECK_EQ(cart2m.Read(0x4000), ExpectedBankByte(65));
    SelectBank(cart2m, 0, 3); // 0x60 -> 0x61 = 97
    CHECK_EQ(cart2m.Read(0x4000), ExpectedBankByte(97));
    SelectBank(cart2m, 1, 3); // 0x61 = 97
    CHECK_EQ(cart2m.Read(0x4000), ExpectedBankByte(97));
    SelectBank(cart2m, 31, 3); // Bank 127.
    CHECK_EQ(cart2m.Read(0x4000), ExpectedBankByte(127));
    SelectBank(cart2m, 0, 0); // Still never bank 0.
    CHECK_EQ(cart2m.Read(0x4000), ExpectedBankByte(1));
    // Upper bits of high register are ignored (only 2 bits).
    SelectBank(cart2m, 1, 0xFF);
    CHECK_EQ(cart2m.Read(0x4000), ExpectedBankByte(97));

    // Mode 1 fixed window for 2 MiB: high bits select banks 32/64/96.
    cart2m.Write(0x6000, 0x01);
    SelectBank(cart2m, 1, 1);
    CHECK_EQ(cart2m.Read(0x0100), ExpectedBankByte(32));
    SelectBank(cart2m, 1, 2);
    CHECK_EQ(cart2m.Read(0x0100), ExpectedBankByte(64));
    SelectBank(cart2m, 1, 3);
    CHECK_EQ(cart2m.Read(0x0100), ExpectedBankByte(96));
    // Mode register only uses bit 0.
    cart2m.Write(0x6000, 0xFE);
    CHECK_EQ(cart2m.Read(0x0100), ExpectedBankByte(0));
    cart2m.Write(0x6000, 0xFF);
    CHECK_EQ(cart2m.Read(0x0100), ExpectedBankByte(96));
    CHECK_EQ(cart2m.Read(0x4000), ExpectedBankByte(97));
}

void TestMbc1MulticartBanking()
{
    // 8 Mbit MBC1 multicart: every 16 KiB bank carries a valid header.
    const std::size_t bankCount = 64;
    std::vector<Byte> rom(bankCount * kBankSize);
    for (std::size_t bank = 0; bank < bankCount; ++bank)
    {
        for (std::size_t i = 0; i < kBankSize; ++i)
        {
            rom[bank * kBankSize + i] = static_cast<Byte>((bank == 0 && i == 0) ? 0 : bank);
        }
        // Place the standard Nintendo logo and a matching header checksum in
        // every bank, as real 8 Mbit MBC1 multicarts do.
        const std::size_t base = bank * kBankSize;
        constexpr std::array<Byte, 48> kLogo{{
            0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B,
            0x03, 0x73, 0x00, 0x83, 0x00, 0x0C, 0x00, 0x0D,
            0x00, 0x08, 0x11, 0x1F, 0x88, 0x89, 0x00, 0x0E,
            0xDC, 0xCC, 0x6E, 0xE6, 0xDD, 0xDD, 0xD9, 0x99,
            0xBB, 0xBB, 0x67, 0x63, 0x6E, 0x0E, 0xEC, 0xCC,
            0xDD, 0xDC, 0x99, 0x9F, 0xBB, 0xB9, 0x33, 0x3E,
        }};
        std::copy(kLogo.begin(), kLogo.end(), rom.begin() + static_cast<std::ptrdiff_t>(base + 0x104));
        for (std::size_t i = 0x134; i <= 0x14C; ++i)
        {
            rom[base + i] = 0;
        }
        rom[base + 0x147] = 0x01; // MBC1
        rom[base + 0x148] = 5;    // 64 banks
        rom[base + 0x149] = 0;
        Byte checksum = 0;
        for (std::size_t i = 0x134; i <= 0x14C; ++i)
        {
            checksum = static_cast<Byte>(checksum - rom[base + i] - 1);
        }
        rom[base + 0x14D] = checksum;
    }
    Cartridge cart = FromBytesOk(std::move(rom));
    CHECK_EQ(cart.RomSize(), bankCount * kBankSize);

    // Mode 0: fixed bank 0; switchable bank uses low 4 bits of BANK1 and
    // BANK2 wired one bit lower.
    cart.Write(0x2000, 16); // Low-4 zero but BANK1 nonzero -> bank 0.
    CHECK_EQ(cart.Read(0x4000), 0);
    cart.Write(0x2000, 0); // Low-4 zero and BANK1 zero -> bank 1.
    CHECK_EQ(cart.Read(0x4000), 1);
    cart.Write(0x4000, 1); // BANK2 bit0 adds 16.
    CHECK_EQ(cart.Read(0x4000), 17);
    cart.Write(0x4000, 3); // BANK2 = 3 adds 48.
    cart.Write(0x2000, 15);
    CHECK_EQ(cart.Read(0x4000), 63);

    // Mode 1: lower window maps BANK2 into bank bits 4-5.
    cart.Write(0x4000, 0);
    cart.Write(0x6000, 1);
    CHECK_EQ(cart.Read(0x0000), 0);
    cart.Write(0x4000, 1);
    CHECK_EQ(cart.Read(0x0000), 16);
    cart.Write(0x4000, 2);
    CHECK_EQ(cart.Read(0x0000), 32);
    cart.Write(0x4000, 3);
    CHECK_EQ(cart.Read(0x0000), 48);
}

void TestMbc1RamBanking()
{
    auto rom = BuildRom(0x10000, CartridgeType::Mbc1RamBattery, 1, 3, "MBC1RAM");
    Cartridge cart = FromBytesOk(std::move(rom));
    CHECK_EQ(cart.RamSize(), 32768);

    // RAM disabled initially.
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.WriteRam(0xA000, 0x11);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);

    // Low nibble 0x0A enables RAM; other values disable it.
    cart.Write(0x0000, 0x0A);
    CHECK_EQ(cart.ReadRam(0xA000), 0x00);
    cart.Write(0x0000, 0x00);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.Write(0x0000, 0xFA); // Low nibble 0x0A still enables.
    CHECK_EQ(cart.ReadRam(0xA000), 0x00);
    cart.Write(0x0000, 0x0B); // Low nibble not 0x0A disables.
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.Write(0x0000, 0x0A);

    // Mode 0: bank_high is ignored for RAM; always bank 0.
    cart.Write(0x4000, 1);
    cart.Write(0x6000, 0);
    cart.WriteRam(0xA000, 0x11);
    cart.WriteRam(0xBFFF, 0x12);
    CHECK_EQ(cart.ReadRam(0xA000), 0x11);
    CHECK_EQ(cart.ReadRam(0xBFFF), 0x12);
    // bank_high=3 still selects bank 0 in mode 0.
    cart.Write(0x4000, 3);
    CHECK_EQ(cart.ReadRam(0xA000), 0x11);
    cart.WriteRam(0xA000, 0x13); // Still writes bank 0.
    CHECK_EQ(cart.ReadRam(0xA000), 0x13);
    cart.WriteRam(0xA000, 0x11);

    // Mode 1: bank_high selects RAM bank 0..3.
    cart.Write(0x6000, 0x01);
    cart.Write(0x4000, 1);
    CHECK_EQ(cart.ReadRam(0xA000), 0x00); // Bank 1 is unwritten.
    cart.WriteRam(0xA000, 0x21);
    cart.WriteRam(0xBFFF, 0x2F);
    CHECK_EQ(cart.ReadRam(0xA000), 0x21);
    CHECK_EQ(cart.ReadRam(0xBFFF), 0x2F);

    cart.Write(0x4000, 2);
    CHECK_EQ(cart.ReadRam(0xA000), 0x00);
    cart.WriteRam(0xA000, 0x31);
    CHECK_EQ(cart.ReadRam(0xA000), 0x31);

    cart.Write(0x4000, 3);
    cart.WriteRam(0xA000, 0x41);
    CHECK_EQ(cart.ReadRam(0xA000), 0x41);

    // Read back banks 1, 2, 3 independently.
    cart.Write(0x4000, 1);
    CHECK_EQ(cart.ReadRam(0xA000), 0x21);
    CHECK_EQ(cart.ReadRam(0xBFFF), 0x2F);
    cart.Write(0x4000, 2);
    CHECK_EQ(cart.ReadRam(0xA000), 0x31);
    cart.Write(0x4000, 3);
    CHECK_EQ(cart.ReadRam(0xA000), 0x41);

    // Only low 2 bits of bank_high select RAM bank: 4 -> 0.
    cart.Write(0x4000, 4);
    CHECK_EQ(cart.ReadRam(0xA000), 0x11);

    // Mode 0 with high=3 reads/writes bank 0, leaving bank 3 intact.
    cart.Write(0x6000, 0x00);
    cart.Write(0x4000, 3);
    CHECK_EQ(cart.ReadRam(0xA000), 0x11);
    cart.WriteRam(0xA000, 0x51);
    CHECK_EQ(cart.ReadRam(0xA000), 0x51);
    cart.Write(0x4000, 3);
    cart.Write(0x6000, 0x01);
    CHECK_EQ(cart.ReadRam(0xA000), 0x41);
    cart.Write(0x6000, 0x00);
    cart.Write(0x4000, 0);
    cart.WriteRam(0xA000, 0x11);

    // Disabled RAM ignores writes and reads 0xFF.
    cart.Write(0x0000, 0x00);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.WriteRam(0xA000, 0x99);
    cart.Write(0x0000, 0x0A);
    CHECK_EQ(cart.ReadRam(0xA000), 0x11);

    // Out-of-window RAM accesses are safe.
    CHECK_EQ(cart.ReadRam(0x9FFF), 0xFF);
    CHECK_EQ(cart.ReadRam(0xC000), 0xFF);
    cart.WriteRam(0x9FFF, 0x77);
    cart.WriteRam(0xC000, 0x77);
    CHECK_EQ(cart.ReadRam(0xA000), 0x11);
}

void TestMbc1RamSizesAndMissingRam()
{
    // MBC1 without RAM type ignores RAM regardless of latch.
    auto noRamRom = BuildRom(0x8000, CartridgeType::Mbc1, 0, 0, "MBC1NORAM");
    Cartridge noRam = FromBytesOk(std::move(noRamRom));
    CHECK_EQ(noRam.RamSize(), 0);
    noRam.Write(0x0000, 0x0A);
    noRam.WriteRam(0xA000, 0x44);
    CHECK_EQ(noRam.ReadRam(0xA000), 0xFF);

    // MBC1+RAM with header RAM size 0 stays safe with no RAM.
    auto zeroRamRom = BuildRom(0x8000, CartridgeType::Mbc1Ram, 0, 0, "MBC1ZERORAM");
    Cartridge zeroRam = FromBytesOk(std::move(zeroRamRom));
    CHECK_EQ(zeroRam.RamSize(), 0);
    zeroRam.Write(0x0000, 0x0A);
    zeroRam.WriteRam(0xA000, 0x44);
    CHECK_EQ(zeroRam.ReadRam(0xA000), 0xFF);

    // 8 KiB RAM (one bank) mirrors bank selection to bank 0 safely.
    auto ram8kRom = BuildRom(0x8000, CartridgeType::Mbc1Ram, 0, 2, "MBC1RAM8K");
    Cartridge ram8k = FromBytesOk(std::move(ram8kRom));
    CHECK_EQ(ram8k.RamSize(), 8192);
    ram8k.Write(0x0000, 0x0A);
    ram8k.Write(0x6000, 0x01);
    ram8k.Write(0x4000, 0x01);
    ram8k.WriteRam(0xA000, 0x66);
    CHECK_EQ(ram8k.ReadRam(0xA000), 0x66);
    ram8k.Write(0x4000, 0x03);
    CHECK_EQ(ram8k.ReadRam(0xA000), 0x66);

    // 2 KiB RAM mirrors across the 8 KiB window.
    auto ram2kRom = BuildRom(0x8000, CartridgeType::Mbc1Ram, 0, 1, "MBC1RAM2K");
    Cartridge ram2k = FromBytesOk(std::move(ram2kRom));
    CHECK_EQ(ram2k.RamSize(), 2048);
    ram2k.Write(0x0000, 0x0A);
    ram2k.WriteRam(0xA000, 0x5A);
    CHECK_EQ(ram2k.ReadRam(0xA000), 0x5A);
    CHECK_EQ(ram2k.ReadRam(0xA800), 0x5A);
    CHECK_EQ(ram2k.ReadRam(0xB000), 0x5A);

    // 128 KiB RAM: only banks 0..3 selectable via 2 high bits.
    auto ram128kRom = BuildRom(0x8000, CartridgeType::Mbc1Ram, 0, 4, "MBC1RAM128K");
    Cartridge ram128k = FromBytesOk(std::move(ram128kRom));
    CHECK_EQ(ram128k.RamSize(), 131072);
    ram128k.Write(0x0000, 0x0A);
    ram128k.Write(0x6000, 0x01);
    ram128k.Write(0x4000, 0x02);
    ram128k.WriteRam(0xA000, 0x7B);
    CHECK_EQ(ram128k.ReadRam(0xA000), 0x7B);
    ram128k.Write(0x4000, 0x03);
    CHECK_EQ(ram128k.ReadRam(0xA000), 0x00);
    ram128k.Write(0x4000, 0x04); // Masks to bank 0.
    CHECK_EQ(ram128k.ReadRam(0xA000), 0x00);
    ram128k.WriteRam(0xA000, 0x0B);
    ram128k.Write(0x4000, 0x00);
    CHECK_EQ(ram128k.ReadRam(0xA000), 0x0B);
    ram128k.Write(0x4000, 0x02);
    CHECK_EQ(ram128k.ReadRam(0xA000), 0x7B);
}

void TestMbc3RomBanking()
{
    auto rom = BuildRom(1u << 20, CartridgeType::Mbc3RamBattery, 5, 3, "MBC3ROM");
    Cartridge cart = FromBytesOk(std::move(rom));
    CHECK_EQ(cart.RamSize(), 32768);
    CHECK_EQ(cart.Read(0x0100), kBank0Fill);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));

    // Low 7 bits select the switchable bank; 0 maps to 1.
    cart.Write(0x2000, 0);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));
    cart.Write(0x2000, 2);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));
    cart.Write(0x2000, 3);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(3));
    CHECK_EQ(cart.Read(0x7FFF), ExpectedBankByte(3));
    // 1 MiB has 64 banks: 127 masks to 63.
    cart.Write(0x2000, 0x7F);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(63));
    cart.Write(0x2000, 0x42); // 66 & 63 = 2.
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));
    cart.Write(0x2000, 0x85); // Bit 7 ignored -> bank 5.
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(5));

    // Fixed lower window is always bank 0.
    CHECK_EQ(cart.Read(0x0100), kBank0Fill);
    CHECK_EQ(cart.Read(0x8000), 0xFF);
    cart.Write(0x8000, 0x03);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(5));
}

void TestMbc3RamAndRtc()
{
    auto rom = BuildRom(1u << 20, CartridgeType::Mbc3RamBattery, 5, 3, "MBC3RAM");
    Cartridge cart = FromBytesOk(std::move(rom));
    CHECK_EQ(cart.RamSize(), 32768);

    std::int64_t now = 1'700'000'000;
    cart.SetRtcTimeSource([&now]() -> std::int64_t { return now; });

    // RAM disabled initially.
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.WriteRam(0xA000, 0x11);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);

    cart.Write(0x0000, 0x0A);
    cart.Write(0x4000, 0x00);
    cart.WriteRam(0xA000, 0x11);
    cart.WriteRam(0xBFFF, 0x12);
    CHECK_EQ(cart.ReadRam(0xA000), 0x11);
    CHECK_EQ(cart.ReadRam(0xBFFF), 0x12);

    cart.Write(0x4000, 0x01);
    CHECK_EQ(cart.ReadRam(0xA000), 0x00);
    cart.WriteRam(0xA000, 0x21);
    cart.WriteRam(0xBFFF, 0x22);
    cart.Write(0x4000, 0x02);
    cart.WriteRam(0xA000, 0x31);
    cart.Write(0x4000, 0x03);
    cart.WriteRam(0xA000, 0x41);

    // Independent RAM banks.
    cart.Write(0x4000, 0x00);
    CHECK_EQ(cart.ReadRam(0xA000), 0x11);
    CHECK_EQ(cart.ReadRam(0xBFFF), 0x12);
    cart.Write(0x4000, 0x01);
    CHECK_EQ(cart.ReadRam(0xA000), 0x21);
    CHECK_EQ(cart.ReadRam(0xBFFF), 0x22);
    cart.Write(0x4000, 0x02);
    CHECK_EQ(cart.ReadRam(0xA000), 0x31);
    cart.Write(0x4000, 0x03);
    CHECK_EQ(cart.ReadRam(0xA000), 0x41);

    // Out-of-range bank selection values are ignored (selection stays 3).
    cart.Write(0x4000, 0x04);
    CHECK_EQ(cart.ReadRam(0xA000), 0x41);
    cart.Write(0x4000, 0x07);
    CHECK_EQ(cart.ReadRam(0xA000), 0x41);

    // Enable latch uses the low nibble 0x0A rule.
    cart.Write(0x0000, 0x00);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.WriteRam(0xA000, 0x99);
    cart.Write(0x0000, 0xFA);
    cart.Write(0x4000, 0x02);
    CHECK_EQ(cart.ReadRam(0xA000), 0x31);
    cart.Write(0x0000, 0x0B);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.Write(0x0000, 0x0A);
    CHECK_EQ(cart.ReadRam(0xA000), 0x31);

    // Out-of-window accesses are safe.
    CHECK_EQ(cart.ReadRam(0x9FFF), 0xFF);
    CHECK_EQ(cart.ReadRam(0xC000), 0xFF);
    cart.WriteRam(0x9FFF, 0x77);
    cart.WriteRam(0xC000, 0x77);
    CHECK_EQ(cart.ReadRam(0xA000), 0x31);

    auto latch = [&cart]() {
        cart.Write(0x6000, 0x00);
        cart.Write(0x6000, 0x01);
    };
    auto readRtc = [&cart](Byte reg) -> Byte {
        cart.Write(0x4000, reg);
        return cart.ReadRam(0xA000);
    };
    auto writeRtc = [&cart](Byte reg, Byte value) {
        cart.Write(0x4000, reg);
        cart.WriteRam(0xA000, value);
    };

    // RTC registers start at zero and are driven by the injected wall clock.
    latch();
    CHECK_EQ(readRtc(0x08), 0x00); // Seconds.
    CHECK_EQ(readRtc(0x09), 0x00); // Minutes.
    CHECK_EQ(readRtc(0x0A), 0x00); // Hours.
    CHECK_EQ(readRtc(0x0B), 0x00); // Day low.
    CHECK_EQ(readRtc(0x0C), 0x00); // Day high.

    now += 1;
    latch();
    CHECK_EQ(readRtc(0x08), 0x01);
    // Latching again without time passing does not advance the clock.
    latch();
    CHECK_EQ(readRtc(0x08), 0x01);
    // A latch without the 0x00 -> 0x01 sequence does nothing.
    now += 1;
    cart.Write(0x4000, 0x08);
    cart.Write(0x6000, 0x01);
    CHECK_EQ(cart.ReadRam(0xA000), 0x01);
    cart.Write(0x6000, 0x00);
    cart.Write(0x6000, 0x02);
    cart.Write(0x6000, 0x01);
    CHECK_EQ(cart.ReadRam(0xA000), 0x01);
    // A full latch after another second exposes 2.
    latch();
    CHECK_EQ(readRtc(0x08), 0x02);

    // Writes update live RTC registers; latched values change on next latch.
    writeRtc(0x08, 0x2A);
    writeRtc(0x09, 0x15);
    writeRtc(0x0A, 0x17);
    writeRtc(0x0B, 0xFE);
    writeRtc(0x0C, 0x01);
    CHECK_EQ(readRtc(0x08), 0x02); // Still the old latched snapshot.
    latch();
    CHECK_EQ(readRtc(0x08), 0x2A);
    CHECK_EQ(readRtc(0x09), 0x15);
    CHECK_EQ(readRtc(0x0A), 0x17);
    CHECK_EQ(readRtc(0x0B), 0xFE);
    CHECK_EQ(readRtc(0x0C), 0x01);

    // Invalid RTC selectors are ignored (selection remains day high).
    cart.Write(0x4000, 0x0D);
    CHECK_EQ(cart.ReadRam(0xA000), 0x01);
    cart.Write(0x4000, 0x7F);
    CHECK_EQ(cart.ReadRam(0xA000), 0x01);

    // Rollover across seconds/minutes/hours/day (day 0x1FE -> 0x1FF).
    writeRtc(0x08, 59);
    writeRtc(0x09, 59);
    writeRtc(0x0A, 23);
    writeRtc(0x0B, 0xFE);
    writeRtc(0x0C, 0x01);
    now += 1;
    latch();
    CHECK_EQ(readRtc(0x08), 0x00);
    CHECK_EQ(readRtc(0x09), 0x00);
    CHECK_EQ(readRtc(0x0A), 0x00);
    CHECK_EQ(readRtc(0x0B), 0xFF);
    CHECK_EQ(readRtc(0x0C), 0x01);

    // Day 0x1FF -> 0 wraps and sets the day carry flag (day-high bit 7).
    writeRtc(0x08, 59);
    writeRtc(0x09, 59);
    writeRtc(0x0A, 23);
    now += 1;
    latch();
    CHECK_EQ(readRtc(0x08), 0x00);
    CHECK_EQ(readRtc(0x09), 0x00);
    CHECK_EQ(readRtc(0x0A), 0x00);
    CHECK_EQ(readRtc(0x0B), 0x00);
    CHECK_EQ(readRtc(0x0C), 0x80);
    // Carry persists as days continue counting.
    now += 1;
    latch();
    CHECK_EQ(readRtc(0x08), 0x01);
    CHECK_EQ(readRtc(0x0B), 0x00);
    CHECK_EQ(readRtc(0x0C), 0x80);
    // Guest can clear the carry flag by writing day-high bit 7.
    writeRtc(0x0C, 0x00);
    latch();
    CHECK_EQ(readRtc(0x0C), 0x00);

    // Halt bit (day-high bit 6) freezes the clock.
    writeRtc(0x0C, 0x40);
    now += 1000;
    latch();
    CHECK_EQ(readRtc(0x08), 0x01);
    CHECK_EQ(readRtc(0x0B), 0x00);
    CHECK_EQ(readRtc(0x0C), 0x40);
    // Clearing halt resumes counting from the current wall-clock time.
    writeRtc(0x0C, 0x00);
    now += 5;
    latch();
    CHECK_EQ(readRtc(0x08), 0x06);
    CHECK_EQ(readRtc(0x0C), 0x00);

    // Invalid seconds/minutes/hours writes are normalized to valid ranges.
    writeRtc(0x08, 75);
    writeRtc(0x09, 61);
    writeRtc(0x0A, 25);
    latch();
    CHECK_EQ(readRtc(0x08), 15);
    CHECK_EQ(readRtc(0x09), 1);
    CHECK_EQ(readRtc(0x0A), 1);

    // A jump of a full 512-day RTC cycle wraps and sets carry.
    writeRtc(0x08, 0);
    writeRtc(0x09, 0);
    writeRtc(0x0A, 0);
    writeRtc(0x0B, 0);
    writeRtc(0x0C, 0);
    now += 512LL * 86400LL;
    latch();
    CHECK_EQ(readRtc(0x08), 0x00);
    CHECK_EQ(readRtc(0x0B), 0x00);
    CHECK_EQ(readRtc(0x0C), 0x80);

    // 8 KiB RAM has one bank; bank selects 1..3 mask to bank 0.
    auto ram8kRom = BuildRom(0x8000, CartridgeType::Mbc3Ram, 0, 2, "MBC3RAM8K");
    Cartridge ram8k = FromBytesOk(std::move(ram8kRom));
    CHECK_EQ(ram8k.RamSize(), 8192);
    ram8k.Write(0x0000, 0x0A);
    ram8k.Write(0x4000, 0x03);
    ram8k.WriteRam(0xA000, 0x66);
    ram8k.Write(0x4000, 0x01);
    CHECK_EQ(ram8k.ReadRam(0xA000), 0x66);

    // Timer-only cart (0x0F) has no RAM but exposes RTC registers.
    auto timerRom =
        BuildRom(0x8000, CartridgeType::Mbc3TimerBattery, 0, 0, "MBC3TIMER");
    Cartridge timer = FromBytesOk(std::move(timerRom));
    CHECK_EQ(timer.RamSize(), 0);
    std::int64_t timerNow = 2'000'000;
    timer.SetRtcTimeSource([&timerNow]() -> std::int64_t { return timerNow; });
    timer.Write(0x0000, 0x0A);
    CHECK_EQ(timer.ReadRam(0xA000), 0xFF); // RAM bank 0, no RAM.
    timer.WriteRam(0xA000, 0x12);
    CHECK_EQ(timer.ReadRam(0xA000), 0xFF);
    timer.Write(0x4000, 0x08);
    timer.Write(0x6000, 0x00);
    timer.Write(0x6000, 0x01);
    CHECK_EQ(timer.ReadRam(0xA000), 0x00);
    timerNow += 5;
    timer.Write(0x6000, 0x00);
    timer.Write(0x6000, 0x01);
    CHECK_EQ(timer.ReadRam(0xA000), 0x05);
    timer.WriteRam(0xA000, 0x0A);
    timer.Write(0x6000, 0x00);
    timer.Write(0x6000, 0x01);
    CHECK_EQ(timer.ReadRam(0xA000), 0x0A);
    timer.Write(0x0000, 0x00);
    CHECK_EQ(timer.ReadRam(0xA000), 0xFF);
}

void TestMbc5Banking()
{
    // 8 MiB = 512 banks to exercise the 9th ROM bank bit.
    auto rom = BuildRom(8u << 20, CartridgeType::Mbc5, 8, 0, "MBC5ROM");
    Cartridge cart = FromBytesOk(std::move(rom));
    CHECK_EQ(cart.Read(0x0100), kBank0Fill);
    // Bank 1 is mapped in the switchable window at power-up.
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));
    // Bank 0 is allowed in the switchable window on MBC5.
    cart.Write(0x2000, 0);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(0));

    cart.Write(0x2000, 1);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));
    cart.Write(0x2000, 2);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));
    cart.Write(0x2000, 0);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(0));

    // 9-bit bank selection: 0x101 = 257.
    cart.Write(0x2000, 0x01);
    cart.Write(0x3000, 0x01);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(257));
    CHECK_EQ(cart.Read(0x7FFF), ExpectedBankByte(257));

    // High bit cleared returns to bank 1.
    cart.Write(0x3000, 0x00);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));

    // Bank 256 (0x100) and bank 511 (0x1FF).
    cart.Write(0x2000, 0x00);
    cart.Write(0x3000, 0x01);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(256));
    cart.Write(0x2000, 0xFF);
    cart.Write(0x3000, 0x01);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(511));
    // Only bit 0 of the high register is used.
    cart.Write(0x3000, 0xFF);
    cart.Write(0x2000, 0x02);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(258));

    // Fixed lower window stays bank 0; out-of-window reads are safe.
    CHECK_EQ(cart.Read(0x0100), kBank0Fill);
    CHECK_EQ(cart.Read(0x8000), 0xFF);
    cart.Write(0x8000, 0x03);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(258));

    // Masking for a smaller ROM (64 KiB = 4 banks).
    auto smallRom = BuildRom(0x10000, CartridgeType::Mbc5, 1, 0, "MBC5SMALL");
    Cartridge small = FromBytesOk(std::move(smallRom));
    small.Write(0x2000, 0x05);
    small.Write(0x3000, 0x00);
    CHECK_EQ(small.Read(0x4000), ExpectedBankByte(1));
    small.Write(0x2000, 0xFF);
    small.Write(0x3000, 0x01);
    CHECK_EQ(small.Read(0x4000), ExpectedBankByte(3));

    // MBC5 RAM banking with 32 KiB RAM (4 banks).
    auto ramRom =
        BuildRom(0x10000, CartridgeType::Mbc5RamBattery, 1, 3, "MBC5RAM");
    Cartridge ramCart = FromBytesOk(std::move(ramRom));
    CHECK_EQ(ramCart.RamSize(), 32768);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0xFF);
    ramCart.WriteRam(0xA000, 0x11);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0xFF);

    ramCart.Write(0x0000, 0x0A);
    ramCart.Write(0x4000, 0x00);
    ramCart.WriteRam(0xA000, 0x11);
    ramCart.WriteRam(0xBFFF, 0x12);
    ramCart.Write(0x4000, 0x01);
    ramCart.WriteRam(0xA000, 0x21);
    ramCart.Write(0x4000, 0x02);
    ramCart.WriteRam(0xA000, 0x31);
    ramCart.Write(0x4000, 0x03);
    ramCart.WriteRam(0xA000, 0x41);

    ramCart.Write(0x4000, 0x00);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x11);
    CHECK_EQ(ramCart.ReadRam(0xBFFF), 0x12);
    ramCart.Write(0x4000, 0x01);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x21);
    ramCart.Write(0x4000, 0x02);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x31);
    ramCart.Write(0x4000, 0x03);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x41);

    // 4-bit RAM bank masked by available banks (4 banks -> & 3).
    ramCart.Write(0x4000, 0x0F);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x41);
    ramCart.Write(0x4000, 0x04);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x11);

    // ROM bank writes do not disturb RAM bank selection.
    ramCart.Write(0x4000, 0x02);
    ramCart.Write(0x2000, 0x02);
    ramCart.Write(0x3000, 0x00);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x31);
    CHECK_EQ(ramCart.Read(0x4000), ExpectedBankByte(2));

    // Enable latch uses low nibble 0x0A.
    ramCart.Write(0x0000, 0x00);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0xFF);
    ramCart.WriteRam(0xA000, 0x99);
    ramCart.Write(0x0000, 0xFA);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x31);
    ramCart.Write(0x0000, 0x0B);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0xFF);
    ramCart.Write(0x0000, 0x0A);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x31);

    CHECK_EQ(ramCart.ReadRam(0x9FFF), 0xFF);
    CHECK_EQ(ramCart.ReadRam(0xC000), 0xFF);
    ramCart.WriteRam(0x9FFF, 0x77);
    ramCart.WriteRam(0xC000, 0x77);
    CHECK_EQ(ramCart.ReadRam(0xA000), 0x31);

    // No-RAM MBC5 type ignores RAM accesses.
    auto noRamRom = BuildRom(0x10000, CartridgeType::Mbc5, 1, 0, "MBC5NORAM");
    Cartridge noRam = FromBytesOk(std::move(noRamRom));
    CHECK_EQ(noRam.RamSize(), 0);
    noRam.Write(0x0000, 0x0A);
    noRam.WriteRam(0xA000, 0x44);
    CHECK_EQ(noRam.ReadRam(0xA000), 0xFF);
}

void TestMbc2BankingAndRam()
{
    // 64 KiB = 4 banks. Header RAM size code 0 still yields built-in 512 bytes.
    auto rom = BuildRom(0x10000, CartridgeType::Mbc2, 1, 0, "MBC2");
    Cartridge cart = FromBytesOk(std::move(rom));
    CHECK_EQ(cart.RamSize(), 512);
    CHECK(!cart.HasBattery());

    // Fixed bank 0 for 0x0000-0x3FFF; initial switchable bank is 1.
    CHECK_EQ(cart.Read(0x0000), kBank0Fill);
    CHECK_EQ(cart.Read(0x3FFF), kBank0Fill);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));
    CHECK_EQ(cart.Read(0x7FFF), ExpectedBankByte(1));

    // RAM is disabled initially; A8=1 write selects ROM bank without enabling RAM.
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.WriteRam(0xA000, 0x0A);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.Write(0x0100, 2); // A8=1 -> ROM bank register.
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    CHECK_EQ(cart.Read(0x0000), kBank0Fill);
    CHECK_EQ(cart.Read(0x3FFF), kBank0Fill);

    // A8=0 write enables RAM on low nibble 0x0A.
    cart.Write(0x0000, 0x0A);
    CHECK_EQ(cart.ReadRam(0xA000), 0xF0);

    // RAM stores low nibbles and reads back 0xF0 | nibble.
    cart.WriteRam(0xA000, 0xAB);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFB);
    cart.WriteRam(0xA001, 0x75);
    CHECK_EQ(cart.ReadRam(0xA001), 0xF5);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFB);

    // 512-byte RAM mirrors through the 8 KiB window via index & 0x1FF.
    CHECK_EQ(cart.ReadRam(0xA200), 0xFB);
    cart.WriteRam(0xBFFF, 0x09);
    CHECK_EQ(cart.ReadRam(0xBFFF), 0xF9);
    CHECK_EQ(cart.ReadRam(0xA1FF), 0xF9);
    cart.WriteRam(0xA200, 0x03);
    CHECK_EQ(cart.ReadRam(0xA000), 0xF3);
    CHECK_EQ(cart.ReadRam(0xA200), 0xF3);

    // A8=0 write with other low nibble disables RAM; writes are ignored.
    cart.Write(0x0200, 0x0B);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    cart.WriteRam(0xA000, 0x0E);
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2)); // Bank select unchanged.
    cart.Write(0x0000, 0xFA); // Low nibble 0x0A enables.
    CHECK_EQ(cart.ReadRam(0xA000), 0xF3); // Earlier value preserved.

    // Register selection uses address bit 8 across 0x0000-0x3FFF.
    cart.Write(0x2100, 0x03); // A8=1 -> bank select.
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(3));
    CHECK_EQ(cart.ReadRam(0xA000), 0xF3); // RAM enable untouched.
    cart.Write(0x2200, 0x00); // A8=0 -> RAM disable, not bank select.
    CHECK_EQ(cart.ReadRam(0xA000), 0xFF);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(3));

    // Low 4 bits only; 0 maps to 1; masked to available banks.
    cart.Write(0x0100, 0x00);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));
    cart.Write(0x0100, 0xF2);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));
    cart.Write(0x0100, 0x07); // 7 masked to 3.
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(3));
    cart.Write(0x0100, 0x04); // Masked to bank 0 (no post-mask 0 -> 1 fixup).
    CHECK_EQ(cart.Read(0x4000), kBank0Fill);
    cart.Write(0x0100, 0x05); // 5 masked to 1.
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));

    // Writes in 0x4000-0x7FFF are ignored on MBC2.
    cart.Write(0x4100, 0x02);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(1));

    // Out-of-window RAM accesses are safe.
    CHECK_EQ(cart.ReadRam(0x9FFF), 0xFF);
    CHECK_EQ(cart.ReadRam(0xC000), 0xFF);
    cart.WriteRam(0x9FFF, 0x77);
    cart.WriteRam(0xC000, 0x77);
    cart.Write(0x0000, 0x0A);
    CHECK_EQ(cart.ReadRam(0xA000), 0xF3);

    // 256 KiB (16 banks): all four bank bits are used, upper bits ignored.
    auto bigRom = BuildRom(0x40000, CartridgeType::Mbc2, 4, 0, "MBC2BIG");
    Cartridge big = FromBytesOk(std::move(bigRom));
    big.Write(0x0100, 0x12); // Low nibble 2.
    CHECK_EQ(big.Read(0x4000), ExpectedBankByte(2));
    big.Write(0x0100, 0x0F);
    CHECK_EQ(big.Read(0x4000), ExpectedBankByte(15));
    big.Write(0x0100, 0x00);
    CHECK_EQ(big.Read(0x4000), ExpectedBankByte(1));

    // Battery variant reports battery and mirrors MBC2 RAM behavior.
    auto battRom = BuildRom(0x10000, CartridgeType::Mbc2Battery, 1, 0, "MBC2BAT");
    Cartridge batt = FromBytesOk(std::move(battRom));
    CHECK_EQ(batt.RamSize(), 512);
    CHECK(batt.HasBattery());
    CHECK_EQ(static_cast<Byte>(batt.Type()), 0x06);
    CHECK_EQ(batt.ReadRam(0xA000), 0xFF);
    batt.Write(0x0000, 0x0A);
    batt.WriteRam(0xA000, 0x5C);
    CHECK_EQ(batt.ReadRam(0xA000), 0xFC);

    // Nonzero header RAM size codes are ignored for MBC2 (always 512 bytes).
    auto oddRamRom = BuildRom(0x10000, CartridgeType::Mbc2, 1, 3, "MBC2RAM3");
    Cartridge oddRam = FromBytesOk(std::move(oddRamRom));
    CHECK_EQ(oddRam.RamSize(), 512);
}

void TestFallbackTypes()
{
    // Unknown cartridge type byte is handled safely and reported.
    auto unknownRom =
        BuildRom(0x8000, static_cast<CartridgeType>(0x99), 0, 0, "UNKNOWN");
    Cartridge unknown = FromBytesOk(std::move(unknownRom));
    CHECK_EQ(static_cast<Byte>(unknown.Type()), 0x99);
    CHECK_EQ(unknown.Read(0x0100), kBank0Fill);
    CHECK(Contains(unknown.GetInfo(), "UNKNOWN"));
    CHECK(Contains(unknown.GetInfo(), "0x99"));
}

void TestAccessBounds()
{
    auto rom = BuildRom(0x10000, CartridgeType::Mbc1Ram, 1, 2, "BOUNDS");
    Cartridge cart = FromBytesOk(std::move(rom));
    cart.Write(0x0000, 0x0A);
    cart.Write(0x2000, 0x02);

    // Reads outside the ROM window.
    CHECK_EQ(cart.Read(0x8000), 0xFF);
    CHECK_EQ(cart.Read(0x9FFF), 0xFF);
    CHECK_EQ(cart.Read(0xA000), 0xFF);
    CHECK_EQ(cart.Read(0xFFFF), 0xFF);

    // Writes outside the ROM window are ignored and do not disturb state.
    cart.Write(0x8000, 0x03);
    cart.Write(0x9FFF, 0x03);
    cart.Write(0xA000, 0x03);
    cart.Write(0xFFFF, 0x03);
    CHECK_EQ(cart.Read(0x4000), ExpectedBankByte(2));

    // Reads/writes outside the RAM window.
    CHECK_EQ(cart.ReadRam(0x0000), 0xFF);
    CHECK_EQ(cart.ReadRam(0x9FFF), 0xFF);
    CHECK_EQ(cart.ReadRam(0xC000), 0xFF);
    CHECK_EQ(cart.ReadRam(0xFFFF), 0xFF);
    cart.WriteRam(0x0000, 0x66);
    cart.WriteRam(0x9FFF, 0x66);
    cart.WriteRam(0xC000, 0x66);
    cart.WriteRam(0xFFFF, 0x66);
    CHECK_EQ(cart.Read(0x0000), kBank0Fill); // ROM bank 0 untouched.
    CHECK_EQ(cart.ReadRam(0xA000), 0x00);
}
} // namespace

int main()
{
    TestValidationAndLoading();
    TestHeaderParsingAndInfo();
    TestRomOnly();
    TestMbc1RomBanking();
    TestMbc1MulticartBanking();
    TestMbc1RamBanking();
    TestMbc1RamSizesAndMissingRam();
    TestMbc3RomBanking();
    TestMbc3RamAndRtc();
    TestMbc5Banking();
    TestMbc2BankingAndRam();
    TestFallbackTypes();
    TestAccessBounds();

    if (gFailures > 0)
    {
        std::println(stderr, "{} cartridge test check(s) failed.", gFailures);
        return EXIT_FAILURE;
    }
    std::println("All cartridge tests passed.");
    return EXIT_SUCCESS;
}
