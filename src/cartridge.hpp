#pragma once

#include <array>
#include <cstddef>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "state.hpp"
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
    Cartridge() noexcept;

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
    [[nodiscard]] bool HasRtc() const noexcept;
    [[nodiscard]] std::string GetInfo() const;

    // Battery-backed RAM persistence. Missing files are ignored on load;
    // truncated/oversized files load min(file size, RAM size) bytes. Saves are
    // written atomically via a temporary file. MBC3 RTC state is stored in a
    // companion `<path>.rtc` file for RTC-capable cartridges.
    [[nodiscard]] std::expected<void, std::string>
    LoadBatteryRam(std::string_view path);
    [[nodiscard]] std::expected<void, std::string>
    SaveBatteryRam(std::string_view path) const;

    // Wall-clock source (seconds since epoch) for the MBC3 RTC. The default uses
    // std::chrono::system_clock. Changing the source re-anchors the RTC at the
    // new source's current time without altering the live RTC registers.
    void SetRtcTimeSource(std::function<std::int64_t()> time_source);

    // Save-state support.
    [[nodiscard]] CartridgeState CaptureState() const;
    void RestoreState(const CartridgeState &state) noexcept;
    [[nodiscard]] RomIdentity Identity() const noexcept;

private:
    static Cartridge FromRom(std::vector<Byte> rom);

    void Initialize();
    [[nodiscard]] std::int64_t ReadClock() const noexcept;
    void SyncRtc() const noexcept;
    void AdvanceRtcBy(std::int64_t seconds) const noexcept;
    void WriteRtcRegister(std::size_t index, Byte value) noexcept;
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

    // MBC1 banking state. Multicarts wire the second bank register one bit
    // lower than a normal 64-bank MBC1 cartridge; the board variant is
    // detected from the repeated headers during initialization.
    Byte rom_bank_low_ = 1;
    Byte bank_high_ = 0;
    Byte mode_ = 0;
    bool mbc1_multicart_ = false;

    // MBC2 banking state (RAM has 512 4-bit entries stored one per byte).
    Byte mbc2_rom_bank_ = 1;

    // MBC3 banking state and wall-clock driven RTC.
    Byte mbc3_rom_bank_ = 1;
    Byte mbc3_ram_rtc_select_ = 0;
    bool rtc_latch_armed_ = false;
    // Live and latched RTC registers: seconds, minutes, hours, day low, day high.
    // Day high bits: bit0 = day bit 8, bit6 = halt, bit7 = day carry.
    mutable std::array<Byte, 5> rtc_regs_{};
    std::array<Byte, 5> rtc_latched_{};
    mutable std::int64_t rtc_anchor_time_ = 0;
    std::function<std::int64_t()> rtc_time_source_;

    // MBC5 banking state.
    Word mbc5_rom_bank_ = 0;
    Byte mbc5_ram_bank_ = 0;
};
