#pragma once

#include <cstddef>
#include <string>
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
    [[nodiscard]] bool Passed() const { return computed == actual; }
};

class Cartridge
{
public:
    static Cartridge Load(const std::string &filepath);
    static Cartridge FromBytes(std::vector<Byte> rom);

    // CPU-visible ROM window: 0x0000-0x7FFF.
    Byte Read(Word address);
    void Write(Word address, Byte value);

    // CPU-visible cartridge RAM window: 0xA000-0xBFFF.
    Byte ReadRam(Word address);
    void WriteRam(Word address, Byte value);

    [[nodiscard]] const std::string &Title() const { return title_; }
    [[nodiscard]] CartridgeType Type() const { return type_; }
    [[nodiscard]] std::size_t RomSize() const { return rom_.size(); }
    [[nodiscard]] std::size_t RamSize() const { return ram_.size(); }
    [[nodiscard]] const HeaderChecksum &Checksum() const { return checksum_; }
    [[nodiscard]] std::string GetInfo() const;

private:
    static Cartridge FromRom(std::vector<Byte> rom);

    void Initialize();
    [[nodiscard]] std::size_t RomBankCount() const;
    [[nodiscard]] bool HasRam() const;

    std::vector<Byte> rom_;
    std::vector<Byte> ram_;
    std::string title_;
    CartridgeType type_ = CartridgeType::RomOnly;
    HeaderChecksum checksum_{};

    // MBC1 banking state.
    bool ram_enabled_ = false;
    Byte rom_bank_low_ = 1;
    Byte bank_high_ = 0;
    Byte mode_ = 0;
};
