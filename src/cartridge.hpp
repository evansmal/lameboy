#pragma once

#include <array>
#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "types.hpp"

enum class CartridgeType : Byte
{
    RomOnly = 0x00,
    Mbc1 = 0x01,
    Mbc1Ram = 0x02,
    Mbc1RamBattery = 0x03,
    Mbc2 = 0x05,
    Mbc2Battery = 0x06,
    RomRam = 0x08,
    RomRamBattery = 0x09,
    Mmm01 = 0x0B,
    Mmm01Ram = 0x0C,
    Mmm01RamBattery = 0x0D,
    Mbc3TimerBattery = 0x0F,
    Mbc3TimerRamBattery = 0x10,
    Mbc3 = 0x11,
    Mbc3Ram = 0x12,
    Mbc3RamBattery = 0x13,
    Mbc5 = 0x19,
    Mbc5Ram = 0x1A,
    Mbc5RamBattery = 0x1B,
    Mbc5Rumble = 0x1C,
    Mbc5RumbleRam = 0x1D,
    Mbc5RumbleRamBattery = 0x1E,
    Mbc6 = 0x20,
    Mbc7SensorRumbleRamBattery = 0x22,
    PocketCamera = 0xFC,
    BandaiTama5 = 0xFD,
    HuC3 = 0xFE,
    HuC1RamBattery = 0xFF,
};

struct HeaderChecksum
{
    Byte computed = 0;
    Byte actual = 0;
    [[nodiscard]] constexpr bool Passed() const noexcept { return computed == actual; }
};

class Cartridge
{
public:
    [[nodiscard]] static std::expected<Cartridge, std::string>
    Load(std::string_view filepath) noexcept;
    [[nodiscard]] static std::expected<Cartridge, std::string>
    FromBytes(std::vector<Byte> rom);

    // CPU-visible ROM window: 0x0000-0x7FFF.
    [[nodiscard]] Byte Read(Word address) noexcept;
    void Write(Word address, Byte value) noexcept;

    // CPU-visible cartridge RAM window: 0xA000-0xBFFF.
    [[nodiscard]] Byte ReadRam(Word address) noexcept;
    void WriteRam(Word address, Byte value) noexcept;

    [[nodiscard]] const std::string &Title() const noexcept { return title_; }
    [[nodiscard]] CartridgeType Type() const noexcept { return type_; }
    [[nodiscard]] std::size_t RomSize() const noexcept { return rom_.size(); }
    [[nodiscard]] std::size_t RamSize() const noexcept { return ram_.size(); }
    [[nodiscard]] bool HasBattery() const noexcept;
    [[nodiscard]] const HeaderChecksum &Checksum() const noexcept { return checksum_; }
    [[nodiscard]] std::string GetInfo() const;

private:
    static Cartridge FromRom(std::vector<Byte> rom);

    void Initialize();
    void AdvanceRtc() noexcept;
    [[nodiscard]] std::size_t RomBankCount() const noexcept;
    [[nodiscard]] bool HasRam() const noexcept;
    [[nodiscard]] std::size_t MapRamOffset(Word address) const noexcept;

    std::vector<Byte> rom_;
    std::vector<Byte> ram_;
    std::string title_;
    CartridgeType type_ = CartridgeType::RomOnly;
    HeaderChecksum checksum_{};

    // Shared RAM enable latch (MBC1/MBC2/MBC3/MBC5).
    bool ram_enabled_ = false;

    // MBC1 banking state.
    Byte rom_bank_low_ = 1;
    Byte bank_high_ = 0;
    Byte mode_ = 0;

    // MBC2 banking state.
    Byte mbc2_rom_bank_ = 1;

    // MBC3 banking state and simplified RTC.
    Byte mbc3_rom_bank_ = 1;
    Byte mbc3_ram_rtc_select_ = 0;
    bool rtc_latch_armed_ = false;
    // Live and latched RTC registers: seconds, minutes, hours, day low, day high.
    std::array<Byte, 5> rtc_regs_{};
    std::array<Byte, 5> rtc_latched_{};

    // MBC5 banking state.
    Word mbc5_rom_bank_ = 0;
    Byte mbc5_ram_bank_ = 0;
};
