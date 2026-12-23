#include "cartridge.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
constexpr std::size_t kRomBankSize = 0x4000;
constexpr std::size_t kRamBankSize = 0x2000;
constexpr std::size_t kHeaderMinSize = 0x0150; // Through 0x014F inclusive.

constexpr std::size_t kTitleOffset = 0x0134;
constexpr std::size_t kTitleLength = 16;
constexpr std::size_t kHeaderChecksumStart = 0x0134;
constexpr std::size_t kHeaderChecksumLength = 0x019; // 0x0134..0x014C.
constexpr std::size_t kCartridgeTypeOffset = 0x0147;
constexpr std::size_t kRomSizeCodeOffset = 0x0148;
constexpr std::size_t kRamSizeCodeOffset = 0x0149;
constexpr std::size_t kHeaderChecksumByteOffset = 0x014D;

constexpr std::size_t kStandardRomBanks = 2; // Code 0 => 32 KiB.
constexpr unsigned int kMaxRomSizeCodeShift = 8;
constexpr Byte kPaddingByte = 0xFF;

constexpr Word kRomWindowEnd = 0x7FFF;
constexpr Word kRomBankSwitchStart = 0x4000;
constexpr Word kRamWindowStart = 0xA000;
constexpr Word kRamWindowEnd = 0xBFFF;
constexpr Word kMbcEnableEnd = 0x1FFF;
constexpr Word kMbc1RomBankEnd = 0x3FFF;
constexpr Word kMbc1BankHighEnd = 0x5FFF;
constexpr Word kMbc5RomBankLowEnd = 0x2FFF;
constexpr Word kMbc5RomBankHighEnd = 0x3FFF;
constexpr Word kMbc5RamBankEnd = 0x5FFF;

constexpr Byte kRamEnableNibble = 0x0A;
constexpr Byte kRamEnableMask = 0x0F;

constexpr std::size_t kMbc2RamSize = 512;
constexpr std::size_t kMbc2RamMask = kMbc2RamSize - 1;
constexpr Word kMbc2RegisterSelectBit = 0x0100;
constexpr Byte kMbc2RomBankMask = 0x0F;
constexpr Byte kMbc2RamNibbleMask = 0x0F;
constexpr Byte kMbc2RamHighNibble = 0xF0;
constexpr std::size_t kMbc1MulticartBankCount = 64;
constexpr std::array<Byte, 48> kNintendoLogo{
    0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B,
    0x03, 0x73, 0x00, 0x83, 0x00, 0x0C, 0x00, 0x0D,
    0x00, 0x08, 0x11, 0x1F, 0x88, 0x89, 0x00, 0x0E,
    0xDC, 0xCC, 0x6E, 0xE6, 0xDD, 0xDD, 0xD9, 0x99,
    0xBB, 0xBB, 0x67, 0x63, 0x6E, 0x0E, 0xEC, 0xCC,
    0xDD, 0xDC, 0x99, 0x9F, 0xBB, 0xB9, 0x33, 0x3E,
};
constexpr std::size_t kNintendoLogoOffset = 0x0104;
constexpr std::size_t kHeaderChecksumOffset = 0x014D;
constexpr Byte kMbc3RamBankMax = 0x03;
constexpr Byte kMbc3RtcSelectMin = 0x08;
constexpr Byte kMbc3RtcSelectMax = 0x0C;
constexpr std::uint32_t kRtcCompanionVersion = 1;
constexpr std::array<Byte, 4> kRtcCompanionMagic{'G', 'B', 'R', 'T'};

constexpr Byte kRtcDayHighMask = 0x01;
constexpr Byte kRtcHaltBit = 0x40;
constexpr Byte kRtcCarryBit = 0x80;
constexpr std::int64_t kRtcSecondsPerMinute = 60;
constexpr std::int64_t kRtcSecondsPerHour = 3600;
constexpr std::int64_t kRtcSecondsPerDay = 86400;
constexpr std::int64_t kRtcDayCount = 512;
constexpr std::int64_t kRtcCycleSeconds = kRtcDayCount * kRtcSecondsPerDay;

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

std::int64_t DefaultRtcTimeSource() noexcept
{
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

std::uint64_t Fnv1a64(std::span<const Byte> data) noexcept
{
    std::uint64_t hash = kFnvOffset;
    for (const Byte value : data)
    {
        hash ^= static_cast<std::uint64_t>(value);
        hash *= kFnvPrime;
    }
    return hash;
}

std::expected<void, std::string> WriteFileAtomic(std::string_view path,
                                                 std::span<const Byte> bytes)
{
    try
    {
        if (path.empty())
        {
            return std::unexpected("Battery save path is empty");
        }
        const std::string target{path};
        const std::string temporary = target + ".tmp";
        {
            std::ofstream out{temporary, std::ios::binary | std::ios::trunc};
            if (!out)
            {
                return std::unexpected(
                    std::format("Could not open {} for writing", temporary));
            }
            if (!bytes.empty())
            {
                out.write(reinterpret_cast<const char *>(bytes.data()),
                          static_cast<std::streamsize>(bytes.size()));
            }
            out.flush();
            if (!out)
            {
                out.close();
                std::error_code removeError;
                std::filesystem::remove(temporary, removeError);
                return std::unexpected(std::format("Could not write {}", temporary));
            }
        }
        std::error_code renameError;
        std::filesystem::rename(temporary, target, renameError);
        if (renameError)
        {
            std::error_code removeError;
            std::filesystem::remove(temporary, removeError);
            return std::unexpected(std::format("Could not replace {}: {}", target,
                                               renameError.message()));
        }
        return {};
    }
    catch (const std::exception &error)
    {
        return std::unexpected(std::format("Failed to write battery save {}: {}",
                                           path, error.what()));
    }
    catch (...)
    {
        return std::unexpected(std::format(
            "Failed to write battery save {}: unknown error", path));
    }
}

std::expected<std::vector<Byte>, std::string> ReadFileBytes(std::string_view path)
{
    try
    {
        std::ifstream file{std::string{path}, std::ios::binary};
        if (!file)
        {
            return std::unexpected(
                std::format("Could not open battery save: {}", path));
        }
        std::vector<Byte> bytes{std::istreambuf_iterator<char>(file),
                                std::istreambuf_iterator<char>()};
        if (file.bad())
        {
            return std::unexpected(
                std::format("Could not read battery save: {}", path));
        }
        return bytes;
    }
    catch (const std::exception &error)
    {
        return std::unexpected(std::format("Failed to read battery save {}: {}",
                                           path, error.what()));
    }
    catch (...)
    {
        return std::unexpected(std::format(
            "Failed to read battery save {}: unknown error", path));
    }
}

constexpr std::array<std::size_t, 6> kRamSizesByCode = {
    0, 2 * 1024, 8 * 1024, 32 * 1024, 128 * 1024, 64 * 1024};

struct TypeNameEntry
{
    CartridgeType type;
    std::string_view name;
};

constexpr std::array kTypeNames = {
    TypeNameEntry{CartridgeType::RomOnly, "ROM ONLY"},
    TypeNameEntry{CartridgeType::Mbc1, "MBC1"},
    TypeNameEntry{CartridgeType::Mbc1Ram, "MBC1+RAM"},
    TypeNameEntry{CartridgeType::Mbc1RamBattery, "MBC1+RAM+BATTERY"},
    TypeNameEntry{CartridgeType::Mbc2, "MBC2"},
    TypeNameEntry{CartridgeType::Mbc2Battery, "MBC2+BATTERY"},
    TypeNameEntry{CartridgeType::RomRam, "ROM+RAM"},
    TypeNameEntry{CartridgeType::RomRamBattery, "ROM+RAM+BATTERY"},
    TypeNameEntry{CartridgeType::Mmm01, "MMM01"},
    TypeNameEntry{CartridgeType::Mmm01Ram, "MMM01+RAM"},
    TypeNameEntry{CartridgeType::Mmm01RamBattery, "MMM01+RAM+BATTERY"},
    TypeNameEntry{CartridgeType::Mbc3TimerBattery, "MBC3+TIMER+BATTERY"},
    TypeNameEntry{CartridgeType::Mbc3TimerRamBattery, "MBC3+TIMER+RAM+BATTERY"},
    TypeNameEntry{CartridgeType::Mbc3, "MBC3"},
    TypeNameEntry{CartridgeType::Mbc3Ram, "MBC3+RAM"},
    TypeNameEntry{CartridgeType::Mbc3RamBattery, "MBC3+RAM+BATTERY"},
    TypeNameEntry{CartridgeType::Mbc5, "MBC5"},
    TypeNameEntry{CartridgeType::Mbc5Ram, "MBC5+RAM"},
    TypeNameEntry{CartridgeType::Mbc5RamBattery, "MBC5+RAM+BATTERY"},
    TypeNameEntry{CartridgeType::Mbc5Rumble, "MBC5+RUMBLE"},
    TypeNameEntry{CartridgeType::Mbc5RumbleRam, "MBC5+RUMBLE+RAM"},
    TypeNameEntry{CartridgeType::Mbc5RumbleRamBattery, "MBC5+RUMBLE+RAM+BATTERY"},
    TypeNameEntry{CartridgeType::Mbc6, "MBC6"},
    TypeNameEntry{CartridgeType::Mbc7SensorRumbleRamBattery,
                  "MBC7+SENSOR+RUMBLE+RAM+BATTERY"},
    TypeNameEntry{CartridgeType::PocketCamera, "POCKET CAMERA"},
    TypeNameEntry{CartridgeType::BandaiTama5, "BANDAI TAMA5"},
    TypeNameEntry{CartridgeType::HuC3, "HuC3"},
    TypeNameEntry{CartridgeType::HuC1RamBattery, "HuC1+RAM+BATTERY"},
};

constexpr std::array kMbc1Types = {
    CartridgeType::Mbc1,
    CartridgeType::Mbc1Ram,
    CartridgeType::Mbc1RamBattery,
};

constexpr std::array kMbc2Types = {
    CartridgeType::Mbc2,
    CartridgeType::Mbc2Battery,
};

constexpr std::array kMbc3Types = {
    CartridgeType::Mbc3TimerBattery,
    CartridgeType::Mbc3TimerRamBattery,
    CartridgeType::Mbc3,
    CartridgeType::Mbc3Ram,
    CartridgeType::Mbc3RamBattery,
};

constexpr std::array kMbc5Types = {
    CartridgeType::Mbc5,
    CartridgeType::Mbc5Ram,
    CartridgeType::Mbc5RamBattery,
    CartridgeType::Mbc5Rumble,
    CartridgeType::Mbc5RumbleRam,
    CartridgeType::Mbc5RumbleRamBattery,
};

constexpr std::array kRamCapableTypes = {
    CartridgeType::RomRam,
    CartridgeType::RomRamBattery,
    CartridgeType::Mbc1Ram,
    CartridgeType::Mbc1RamBattery,
    CartridgeType::Mbc2,
    CartridgeType::Mbc2Battery,
    CartridgeType::Mmm01Ram,
    CartridgeType::Mmm01RamBattery,
    CartridgeType::Mbc3TimerRamBattery,
    CartridgeType::Mbc3Ram,
    CartridgeType::Mbc3RamBattery,
    CartridgeType::Mbc5Ram,
    CartridgeType::Mbc5RamBattery,
    CartridgeType::Mbc5RumbleRam,
    CartridgeType::Mbc5RumbleRamBattery,
    CartridgeType::Mbc7SensorRumbleRamBattery,
    CartridgeType::PocketCamera,
    CartridgeType::HuC1RamBattery,
};

constexpr std::array kBatteryTypes = {
    CartridgeType::RomRamBattery,
    CartridgeType::Mbc1RamBattery,
    CartridgeType::Mbc2Battery,
    CartridgeType::Mmm01RamBattery,
    CartridgeType::Mbc3TimerBattery,
    CartridgeType::Mbc3TimerRamBattery,
    CartridgeType::Mbc3RamBattery,
    CartridgeType::Mbc5RamBattery,
    CartridgeType::Mbc5RumbleRamBattery,
    CartridgeType::Mbc7SensorRumbleRamBattery,
    CartridgeType::PocketCamera,
    CartridgeType::BandaiTama5,
    CartridgeType::HuC3,
    CartridgeType::HuC1RamBattery,
};

constexpr bool ContainsType(const auto &types, CartridgeType type) noexcept
{
    for (const CartridgeType candidate : types)
    {
        if (candidate == type)
        {
            return true;
        }
    }
    return false;
}

constexpr bool IsMbc1Type(CartridgeType type) noexcept
{
    return ContainsType(kMbc1Types, type);
}

constexpr bool IsMbc2Type(CartridgeType type) noexcept
{
    return ContainsType(kMbc2Types, type);
}

constexpr bool IsMbc3Type(CartridgeType type) noexcept
{
    return ContainsType(kMbc3Types, type);
}

constexpr bool IsMbc5Type(CartridgeType type) noexcept
{
    return ContainsType(kMbc5Types, type);
}

constexpr bool TypeSupportsRam(CartridgeType type) noexcept
{
    return ContainsType(kRamCapableTypes, type);
}

constexpr std::string_view TypeName(CartridgeType type) noexcept
{
    for (const auto &entry : kTypeNames)
    {
        if (entry.type == type)
        {
            return entry.name;
        }
    }
    return "UNKNOWN";
}

constexpr std::size_t RamSizeForCode(Byte code) noexcept
{
    const auto index = static_cast<std::size_t>(code);
    return index < kRamSizesByCode.size() ? kRamSizesByCode[index] : 0;
}

constexpr std::size_t MaskBank(std::size_t bank, std::size_t bankCount) noexcept
{
    if (bankCount == 0)
    {
        return 0;
    }
    if ((bankCount & (bankCount - 1)) == 0)
    {
        return bank & (bankCount - 1);
    }
    return bank % bankCount;
}

constexpr Byte ComputeHeaderChecksum(std::span<const Byte> rom) noexcept
{
    if (rom.size() < kHeaderChecksumStart + kHeaderChecksumLength)
    {
        return 0;
    }

    Byte checksum = 0;
    for (const Byte value :
         rom.subspan(kHeaderChecksumStart, kHeaderChecksumLength))
    {
        checksum = static_cast<Byte>(checksum - value - 1);
    }
    return checksum;
}

bool HasValidHeaderAtBank(std::span<const Byte> rom, std::size_t bank) noexcept
{
    const std::size_t base = bank * kRomBankSize;
    if (base + kHeaderMinSize > rom.size())
    {
        return false;
    }
    const auto header = rom.subspan(base, kHeaderMinSize);
    if (!std::ranges::equal(
            header.subspan(kNintendoLogoOffset, kNintendoLogo.size()),
            kNintendoLogo))
    {
        return false;
    }
    const Byte computed = ComputeHeaderChecksum(header);
    return computed == header[kHeaderChecksumOffset];
}

std::string SanitizeTitle(const std::string &title)
{
    std::string safeTitle;
    safeTitle.reserve(title.size());
    for (const char ch : title)
    {
        const auto byte = static_cast<unsigned char>(ch);
        safeTitle.push_back(byte >= 0x20u && byte < 0x7Fu ? ch : '?');
    }
    if (safeTitle.empty())
    {
        safeTitle = "(none)";
    }
    return safeTitle;
}
} // namespace

Cartridge::Cartridge() noexcept
{
    rtc_time_source_ = DefaultRtcTimeSource;
    rtc_anchor_time_ = ReadClock();
}

std::expected<Cartridge, std::string> Cartridge::Load(std::string_view filepath) noexcept
{
    try
    {
        std::ifstream file{std::string{filepath}, std::ios::binary};
        if (!file)
        {
            return std::unexpected(std::format("Could not open ROM: {}", filepath));
        }

        std::vector<Byte> rom{std::istreambuf_iterator<char>(file),
                              std::istreambuf_iterator<char>()};
        if (file.bad())
        {
            return std::unexpected(std::format("Could not read ROM: {}", filepath));
        }
        if (rom.empty())
        {
            return std::unexpected(std::format("ROM file is empty: {}", filepath));
        }
        return FromBytes(std::move(rom));
    }
    catch (const std::exception &error)
    {
        return std::unexpected(
            std::format("Failed to load ROM {}: {}", filepath, error.what()));
    }
    catch (...)
    {
        return std::unexpected(
            std::format("Failed to load ROM {}: unknown error", filepath));
    }
}

std::expected<Cartridge, std::string> Cartridge::FromBytes(std::vector<Byte> rom)
{
    if (rom.size() < kHeaderMinSize)
    {
        return std::unexpected(std::format(
            "ROM is too small: {} bytes (need at least {} bytes for the header)",
            rom.size(), kHeaderMinSize));
    }
    return FromRom(std::move(rom));
}

Cartridge Cartridge::FromRom(std::vector<Byte> rom)
{
    Cartridge cartridge;
    cartridge.rom_ = std::move(rom);
    cartridge.Initialize();
    return cartridge;
}

void Cartridge::Initialize()
{
    // Reset banking state.
    ram_enabled_ = false;
    rom_bank_low_ = 1;
    bank_high_ = 0;
    mode_ = 0;
    mbc1_multicart_ = false;

    mbc2_rom_bank_ = 1;

    mbc3_rom_bank_ = 1;
    mbc3_ram_rtc_select_ = 0;
    rtc_latch_armed_ = false;
    std::ranges::fill(rtc_regs_, Byte{0});
    std::ranges::fill(rtc_latched_, Byte{0});
    if (!rtc_time_source_)
    {
        rtc_time_source_ = DefaultRtcTimeSource;
    }
    rtc_anchor_time_ = ReadClock();

    // Hardware maps bank 1 into 0x4000-0x7FFF at power-up; unlike MBC1,
    // MBC5 can subsequently select bank 0 explicitly in that window.
    mbc5_rom_bank_ = 1;
    mbc5_ram_bank_ = 0;

    const std::span<const Byte> romView{rom_};

    // Title: 16 bytes at 0x0134-0x0143, trailing NUL and spaces trimmed.
    const auto titleField = romView.subspan(kTitleOffset, kTitleLength);
    title_.resize(kTitleLength);
    std::ranges::transform(titleField, title_.begin(), [](Byte value) noexcept {
        return static_cast<char>(value);
    });
    while (!title_.empty() && (title_.back() == '\0' || title_.back() == ' '))
    {
        title_.pop_back();
    }

    type_ = static_cast<CartridgeType>(romView[kCartridgeTypeOffset]);
    const Byte romSizeCode = romView[kRomSizeCodeOffset];
    const Byte ramSizeCode = romView[kRamSizeCodeOffset];

    // Header checksum over 0x0134-0x014C.
    checksum_.computed = ComputeHeaderChecksum(romView);
    checksum_.actual = romView[kHeaderChecksumByteOffset];

    // Normalize ROM to a multiple of 16 KiB, padding with 0xFF.
    std::size_t paddedSize = rom_.size();
    if (paddedSize % kRomBankSize != 0)
    {
        paddedSize += kRomBankSize - (paddedSize % kRomBankSize);
    }

    const std::size_t declaredBanks =
        romSizeCode == 0
            ? kStandardRomBanks
            : std::size_t{2}
                  << std::min<unsigned int>(
                         static_cast<unsigned int>(romSizeCode),
                         kMaxRomSizeCodeShift);
    const std::size_t declaredSize = declaredBanks * kRomBankSize;
    const std::size_t finalSize = std::max(paddedSize, declaredSize);
    if (finalSize > rom_.size())
    {
        const std::size_t oldSize = rom_.size();
        rom_.resize(finalSize);
        std::ranges::fill(std::span<Byte>{rom_}.subspan(oldSize), kPaddingByte);
    }

    // An 8 Mbit MBC1 multicart repeats a valid header (Nintendo logo and
    // header checksum) in every 16 KiB bank. Normal MBC1 cartridges only carry
    // the header in bank 0, so the repeated headers identify the wiring.
    if (IsMbc1Type(type_) &&
        rom_.size() / kRomBankSize == kMbc1MulticartBankCount)
    {
        mbc1_multicart_ = true;
        for (std::size_t bank = 0; bank < kMbc1MulticartBankCount; ++bank)
        {
            if (!HasValidHeaderAtBank(rom_, bank))
            {
                mbc1_multicart_ = false;
                break;
            }
        }
    }

    // MBC2 carts always have 512 bytes of built-in 4-bit RAM; the header RAM
    // size code is ignored for them.
    const std::size_t ramSize =
        IsMbc2Type(type_) ? kMbc2RamSize : RamSizeForCode(ramSizeCode);
    ram_.assign(ramSize, Byte{0});
}

std::int64_t Cartridge::ReadClock() const noexcept
{
    if (!rtc_time_source_)
    {
        return 0;
    }
    return rtc_time_source_();
}

void Cartridge::SetRtcTimeSource(std::function<std::int64_t()> time_source)
{
    rtc_time_source_ = std::move(time_source);
    rtc_anchor_time_ = ReadClock();
}

void Cartridge::SyncRtc() const noexcept
{
    if (!HasRtc())
    {
        return;
    }
    const std::int64_t now = ReadClock();
    const std::int64_t elapsed = now - rtc_anchor_time_;
    rtc_anchor_time_ = now;
    if ((rtc_regs_[4] & kRtcHaltBit) != 0 || elapsed <= 0)
    {
        return;
    }
    AdvanceRtcBy(elapsed);
}

void Cartridge::AdvanceRtcBy(std::int64_t seconds) const noexcept
{
    if (seconds <= 0)
    {
        return;
    }

    const std::int64_t day = ((static_cast<std::int64_t>(rtc_regs_[4]) & 0x01) << 8) |
                             static_cast<std::int64_t>(rtc_regs_[3]);
    const std::int64_t hours = static_cast<std::int64_t>(rtc_regs_[2]) % 24;
    const std::int64_t minutes = static_cast<std::int64_t>(rtc_regs_[1]) % 60;
    const std::int64_t secs = static_cast<std::int64_t>(rtc_regs_[0]) % 60;

    std::int64_t total =
        (((day * 24 + hours) * 60 + minutes) * 60 + secs);
    bool carry = false;
    if (seconds >= kRtcCycleSeconds)
    {
        carry = true;
    }
    total += seconds % kRtcCycleSeconds;
    if (total >= kRtcCycleSeconds)
    {
        carry = true;
        total %= kRtcCycleSeconds;
    }
    if (carry)
    {
        rtc_regs_[4] = static_cast<Byte>(rtc_regs_[4] | kRtcCarryBit);
    }

    const std::int64_t newDay = total / kRtcSecondsPerDay;
    total %= kRtcSecondsPerDay;
    const std::int64_t newHours = total / kRtcSecondsPerHour;
    total %= kRtcSecondsPerHour;
    const std::int64_t newMinutes = total / kRtcSecondsPerMinute;
    const std::int64_t newSeconds = total % kRtcSecondsPerMinute;

    rtc_regs_[0] = static_cast<Byte>(newSeconds);
    rtc_regs_[1] = static_cast<Byte>(newMinutes);
    rtc_regs_[2] = static_cast<Byte>(newHours);
    rtc_regs_[3] = static_cast<Byte>(newDay & 0xFF);
    rtc_regs_[4] = static_cast<Byte>(
        (rtc_regs_[4] & (kRtcHaltBit | kRtcCarryBit)) |
        ((static_cast<unsigned int>(newDay) >> 8) & kRtcDayHighMask));
}

void Cartridge::WriteRtcRegister(std::size_t index, Byte value) noexcept
{
    switch (index)
    {
    case 0:
        rtc_regs_[0] = static_cast<Byte>(value % 60);
        break;
    case 1:
        rtc_regs_[1] = static_cast<Byte>(value % 60);
        break;
    case 2:
        rtc_regs_[2] = static_cast<Byte>(value % 24);
        break;
    case 3:
        rtc_regs_[3] = value;
        break;
    case 4:
        rtc_regs_[4] = static_cast<Byte>((rtc_regs_[4] & ~(kRtcDayHighMask | kRtcHaltBit | kRtcCarryBit)) |
                                         (value & (kRtcDayHighMask | kRtcHaltBit | kRtcCarryBit)));
        break;
    default:
        break;
    }
}

std::size_t Cartridge::RomBankCount() const noexcept
{
    if (rom_.empty())
    {
        return 0;
    }
    if (rom_.size() < kRomBankSize)
    {
        return 1;
    }
    return rom_.size() / kRomBankSize;
}

bool Cartridge::HasRam() const noexcept
{
    return !ram_.empty() && TypeSupportsRam(type_);
}

bool Cartridge::HasBattery() const noexcept
{
    return ContainsType(kBatteryTypes, type_);
}

std::size_t Cartridge::MapRamOffset(Word address) const noexcept
{
    if (ram_.empty())
    {
        return ram_.size();
    }

    const std::size_t addressInBank =
        static_cast<std::size_t>(address - kRamWindowStart);
    if (IsMbc2Type(type_))
    {
        return addressInBank & 0x1FFu;
    }
    if (ram_.size() < kRamBankSize)
    {
        // Small (e.g. 2 KiB) RAM: mirror across the 8 KiB window.
        return addressInBank % ram_.size();
    }

    const std::size_t bankCount = ram_.size() / kRamBankSize;
    std::size_t bank = 0;
    if (IsMbc1Type(type_))
    {
        if ((mode_ & 0x01) != 0)
        {
            bank = static_cast<std::size_t>(bank_high_ & 0x03);
        }
    }
    else if (IsMbc3Type(type_))
    {
        if (mbc3_ram_rtc_select_ <= kMbc3RamBankMax)
        {
            bank = static_cast<std::size_t>(mbc3_ram_rtc_select_);
        }
    }
    else if (IsMbc5Type(type_))
    {
        bank = static_cast<std::size_t>(mbc5_ram_bank_ & 0x0F);
    }
    bank %= bankCount;
    return bank * kRamBankSize + addressInBank;
}

Byte Cartridge::Read(Word address) noexcept
{
    if (rom_.empty() || address > kRomWindowEnd)
    {
        return 0xFF;
    }

    if (IsMbc1Type(type_))
    {
        const std::size_t bankCount = RomBankCount();
        std::size_t bank = 0;
        std::size_t offsetInBank = 0;

        const std::size_t highBits =
            static_cast<std::size_t>(bank_high_ & 0x03);
        if (address < kRomBankSwitchStart)
        {
            offsetInBank = address;
            if ((mode_ & 0x01) != 0)
            {
                // Mode 1 maps the high bank bits into the fixed lower window.
                // Multicart wiring places the high bits one bit lower.
                bank = mbc1_multicart_ ? (highBits << 4) : (highBits << 5);
                bank = MaskBank(bank, bankCount);
            }
        }
        else
        {
            offsetInBank = address - kRomBankSwitchStart;
            const std::size_t lowBits =
                static_cast<std::size_t>(rom_bank_low_ & 0x1F);
            if (mbc1_multicart_)
            {
                bank = (highBits << 4) | (lowBits & 0x0F);
                if (rom_bank_low_ == 0)
                {
                    ++bank;
                }
            }
            else
            {
                bank = (highBits << 5) | lowBits;
                if (lowBits == 0)
                {
                    ++bank;
                }
            }
            // The bank number is masked to the ROM size after the zero-bank
            // adjustment; a masked result of 0 maps to bank 0, not bank 1.
            bank = MaskBank(bank, bankCount);
        }

        const std::size_t offset = bank * kRomBankSize + offsetInBank;
        return offset < rom_.size() ? rom_[offset] : 0xFF;
    }

    if (IsMbc2Type(type_))
    {
        const std::size_t bankCount = RomBankCount();
        if (address < kRomBankSwitchStart)
        {
            return static_cast<std::size_t>(address) < rom_.size()
                       ? rom_[address]
                       : 0xFF;
        }
        std::size_t bank =
            static_cast<std::size_t>(mbc2_rom_bank_ & kMbc2RomBankMask);
        if (bank == 0)
        {
            bank = 1;
        }
        bank = MaskBank(bank, bankCount);
        const std::size_t offset =
            bank * kRomBankSize + static_cast<std::size_t>(address - kRomBankSwitchStart);
        return offset < rom_.size() ? rom_[offset] : 0xFF;
    }

    if (IsMbc3Type(type_))
    {
        const std::size_t bankCount = RomBankCount();
        if (address < kRomBankSwitchStart)
        {
            return static_cast<std::size_t>(address) < rom_.size()
                       ? rom_[address]
                       : 0xFF;
        }
        std::size_t bank = static_cast<std::size_t>(mbc3_rom_bank_ & 0x7F);
        if (bank == 0)
        {
            bank = 1;
        }
        bank = MaskBank(bank, bankCount);
        if (bank == 0 && bankCount > 1)
        {
            bank = 1;
        }
        const std::size_t offset =
            bank * kRomBankSize + static_cast<std::size_t>(address - kRomBankSwitchStart);
        return offset < rom_.size() ? rom_[offset] : 0xFF;
    }

    if (IsMbc5Type(type_))
    {
        const std::size_t bankCount = RomBankCount();
        if (address < kRomBankSwitchStart)
        {
            return static_cast<std::size_t>(address) < rom_.size()
                       ? rom_[address]
                       : 0xFF;
        }
        // MBC5 allows bank 0 in the switchable window and supports 9-bit
        // bank numbers.
        const std::size_t bank =
            MaskBank(static_cast<std::size_t>(mbc5_rom_bank_ & 0x1FF), bankCount);
        const std::size_t offset =
            bank * kRomBankSize + static_cast<std::size_t>(address - kRomBankSwitchStart);
        return offset < rom_.size() ? rom_[offset] : 0xFF;
    }

    // ROM-only (0x00, 0x08, 0x09) direct mapping.
    // Remaining unsupported types (MMM01/MBC6/MBC7/HuC etc.) use the same
    // safe no-banking fallback: only the first 32 KiB window is linearly
    // addressable, and MBC control writes are ignored. This never reads out
    // of bounds.
    return address < rom_.size() ? rom_[address] : 0xFF;
}

void Cartridge::Write(Word address, Byte value) noexcept
{
    if (address > kRomWindowEnd)
    {
        return;
    }

    if (IsMbc1Type(type_))
    {
        if (address <= kMbcEnableEnd)
        {
            ram_enabled_ = (value & kRamEnableMask) == kRamEnableNibble;
        }
        else if (address <= kMbc1RomBankEnd)
        {
            rom_bank_low_ = static_cast<Byte>(value & 0x1F);
        }
        else if (address <= kMbc1BankHighEnd)
        {
            bank_high_ = static_cast<Byte>(value & 0x03);
        }
        else
        {
            mode_ = static_cast<Byte>(value & 0x01);
        }
        return;
    }

    if (IsMbc2Type(type_))
    {
        if (address <= kMbc1RomBankEnd)
        {
            // A8 selects between the RAM enable latch (A8=0) and ROM bank
            // register (A8=1) across the entire 0x0000-0x3FFF range.
            if ((address & kMbc2RegisterSelectBit) == 0)
            {
                ram_enabled_ = (value & kRamEnableMask) == kRamEnableNibble;
            }
            else
            {
                mbc2_rom_bank_ = static_cast<Byte>(value & kMbc2RomBankMask);
            }
        }
        return;
    }

    if (IsMbc3Type(type_))
    {
        if (address <= kMbcEnableEnd)
        {
            ram_enabled_ = (value & kRamEnableMask) == kRamEnableNibble;
        }
        else if (address <= kMbc1RomBankEnd)
        {
            mbc3_rom_bank_ = static_cast<Byte>(value & 0x7F);
        }
        else if (address <= kMbc1BankHighEnd)
        {
            // 0x00-0x03 select an RAM bank; 0x08-0x0C select an RTC register.
            // Any other value is ignored, preserving the current selection.
            if (value <= kMbc3RamBankMax ||
                (value >= kMbc3RtcSelectMin && value <= kMbc3RtcSelectMax))
            {
                mbc3_ram_rtc_select_ = value;
            }
        }
        else
        {
            // RTC latch sequence: write 0x00 followed by 0x01.
            if (value == 0x00)
            {
                rtc_latch_armed_ = true;
            }
            else if (value == 0x01)
            {
                if (rtc_latch_armed_)
                {
                    SyncRtc();
                    rtc_latched_ = rtc_regs_;
                }
                rtc_latch_armed_ = false;
            }
            else
            {
                rtc_latch_armed_ = false;
            }
        }
        return;
    }

    if (IsMbc5Type(type_))
    {
        if (address <= kMbcEnableEnd)
        {
            ram_enabled_ = (value & kRamEnableMask) == kRamEnableNibble;
        }
        else if (address <= kMbc5RomBankLowEnd)
        {
            mbc5_rom_bank_ = static_cast<Word>((mbc5_rom_bank_ & 0x100u) | value);
        }
        else if (address <= kMbc5RomBankHighEnd)
        {
            mbc5_rom_bank_ = static_cast<Word>(
                (mbc5_rom_bank_ & 0x0FFu) | ((value & 0x01u) != 0 ? 0x100u : 0u));
        }
        else if (address <= kMbc5RamBankEnd)
        {
            mbc5_ram_bank_ = static_cast<Byte>(value & 0x0F);
        }
        // 0x6000-0x7FFF is unused on MBC5.
        return;
    }
    // ROM-only and fallback types ignore writes to the ROM window.
}

Byte Cartridge::ReadRam(Word address) noexcept
{
    if (address < kRamWindowStart || address > kRamWindowEnd)
    {
        return 0xFF;
    }

    if (IsMbc2Type(type_))
    {
        if (!ram_enabled_ || ram_.empty())
        {
            return 0xFF;
        }
        const std::size_t index =
            static_cast<std::size_t>(address - kRamWindowStart) & kMbc2RamMask;
        return static_cast<Byte>(kMbc2RamHighNibble | (ram_[index] & kMbc2RamNibbleMask));
    }

    if (IsMbc3Type(type_))
    {
        if (!ram_enabled_)
        {
            return 0xFF;
        }
        const Byte select = mbc3_ram_rtc_select_;
        if (select >= kMbc3RtcSelectMin && select <= kMbc3RtcSelectMax)
        {
            return rtc_latched_[static_cast<std::size_t>(select - kMbc3RtcSelectMin)];
        }
        if (select > kMbc3RamBankMax || !HasRam())
        {
            return 0xFF;
        }
        const std::size_t offset = MapRamOffset(address);
        return offset < ram_.size() ? ram_[offset] : 0xFF;
    }

    if (!HasRam())
    {
        return 0xFF;
    }
    if ((IsMbc1Type(type_) || IsMbc5Type(type_)) && !ram_enabled_)
    {
        return 0xFF;
    }

    const std::size_t offset = MapRamOffset(address);
    return offset < ram_.size() ? ram_[offset] : 0xFF;
}

void Cartridge::WriteRam(Word address, Byte value) noexcept
{
    if (address < kRamWindowStart || address > kRamWindowEnd)
    {
        return;
    }

    if (IsMbc2Type(type_))
    {
        if (!ram_enabled_ || ram_.empty())
        {
            return;
        }
        const std::size_t index =
            static_cast<std::size_t>(address - kRamWindowStart) & kMbc2RamMask;
        ram_[index] = static_cast<Byte>(value & kMbc2RamNibbleMask);
        return;
    }

    if (IsMbc3Type(type_))
    {
        if (!ram_enabled_)
        {
            return;
        }
        const Byte select = mbc3_ram_rtc_select_;
        if (select >= kMbc3RtcSelectMin && select <= kMbc3RtcSelectMax)
        {
            const std::size_t index =
                static_cast<std::size_t>(select - kMbc3RtcSelectMin);
            // Materialize elapsed wall-clock time, then update the live
            // register. Latched registers change only on a latch sequence.
            SyncRtc();
            WriteRtcRegister(index, value);
            return;
        }
        if (select > kMbc3RamBankMax || !HasRam())
        {
            return;
        }
        const std::size_t offset = MapRamOffset(address);
        if (offset < ram_.size())
        {
            ram_[offset] = value;
        }
        return;
    }

    if (!HasRam())
    {
        return;
    }
    if ((IsMbc1Type(type_) || IsMbc5Type(type_)) && !ram_enabled_)
    {
        return;
    }

    const std::size_t offset = MapRamOffset(address);
    if (offset < ram_.size())
    {
        ram_[offset] = value;
    }
}

bool Cartridge::HasRtc() const noexcept
{
    return IsMbc3Type(type_);
}

std::expected<void, std::string>
Cartridge::LoadBatteryRam(std::string_view path)
{
    if (!HasBattery())
    {
        return std::unexpected("Cartridge does not have battery-backed RAM");
    }

    try
    {
        const std::string savePath{path};
        std::error_code existsError;
        const bool saveExists = std::filesystem::exists(savePath, existsError);
        if (existsError)
        {
            return std::unexpected(
                std::format("Could not inspect battery save {}: {}", savePath,
                            existsError.message()));
        }
        if (saveExists)
        {
            auto bytes = ReadFileBytes(savePath);
            if (!bytes)
            {
                return std::unexpected(bytes.error());
            }
            std::ranges::fill(ram_, Byte{0});
            const std::size_t count =
                std::min(bytes->size(), ram_.size());
            std::copy_n(bytes->begin(), count, ram_.begin());
            if (IsMbc2Type(type_))
            {
                for (Byte &value : ram_)
                {
                    value = static_cast<Byte>(value & 0x0Fu);
                }
            }
        }

        if (HasRtc())
        {
            const std::string companion = savePath + ".rtc";
            existsError.clear();
            const bool rtcExists =
                std::filesystem::exists(companion, existsError);
            if (existsError)
            {
                return std::unexpected(std::format(
                    "Could not inspect RTC save {}: {}", companion,
                    existsError.message()));
            }
            if (rtcExists)
            {
                auto bytes = ReadFileBytes(companion);
                if (!bytes)
                {
                    return std::unexpected(bytes.error());
                }
                StateReader reader(*bytes);
                const auto magic = reader.ReadSubspan(kRtcCompanionMagic.size());
                if (reader.Ok() &&
                    !std::ranges::equal(magic, kRtcCompanionMagic))
                {
                    reader.Fail("bad RTC companion magic");
                }
                const std::uint32_t version = reader.ReadU32();
                if (reader.Ok() && version != kRtcCompanionVersion)
                {
                    reader.Fail(std::format(
                        "unsupported RTC companion version {}", version));
                }
                std::array<Byte, 5> regs{};
                reader.ReadBytes(regs);
                const std::int64_t anchor = reader.ReadI64();
                if (!reader.Ok())
                {
                    return std::unexpected(std::format(
                        "Invalid RTC companion file {}: {}", companion,
                        reader.Error()));
                }
                if (!reader.AtEnd())
                {
                    return std::unexpected(std::format(
                        "Invalid RTC companion file {}: trailing data",
                        companion));
                }
                rtc_regs_ = regs;
                rtc_latched_ = regs;
                rtc_anchor_time_ = anchor;
                rtc_latch_armed_ = false;
            }
        }
        return {};
    }
    catch (const std::exception &error)
    {
        return std::unexpected(std::format("Failed to load battery save {}: {}",
                                           path, error.what()));
    }
    catch (...)
    {
        return std::unexpected(std::format(
            "Failed to load battery save {}: unknown error", path));
    }
}

std::expected<void, std::string>
Cartridge::SaveBatteryRam(std::string_view path) const
{
    if (!HasBattery())
    {
        return std::unexpected("Cartridge does not have battery-backed RAM");
    }

    try
    {
        auto ramResult = WriteFileAtomic(path, ram_);
        if (!ramResult)
        {
            return ramResult;
        }
        if (HasRtc())
        {
            SyncRtc();
            StateWriter writer;
            writer.WriteBytes(kRtcCompanionMagic);
            writer.WriteU32(kRtcCompanionVersion);
            writer.WriteBytes(rtc_regs_);
            writer.WriteI64(rtc_anchor_time_);
            const std::string companion = std::string{path} + ".rtc";
            auto rtcResult = WriteFileAtomic(companion, writer.Data());
            if (!rtcResult)
            {
                return rtcResult;
            }
        }
        return {};
    }
    catch (const std::exception &error)
    {
        return std::unexpected(std::format("Failed to save battery save {}: {}",
                                           path, error.what()));
    }
    catch (...)
    {
        return std::unexpected(std::format(
            "Failed to save battery save {}: unknown error", path));
    }
}

CartridgeState Cartridge::CaptureState() const
{
    SyncRtc();
    CartridgeState state;
    state.ram_enabled = ram_enabled_;
    state.rom_bank_low = rom_bank_low_;
    state.bank_high = bank_high_;
    state.mode = mode_;
    state.mbc2_rom_bank = mbc2_rom_bank_;
    state.mbc3_rom_bank = mbc3_rom_bank_;
    state.mbc3_ram_rtc_select = mbc3_ram_rtc_select_;
    state.rtc_latch_armed = rtc_latch_armed_;
    state.mbc5_rom_bank = mbc5_rom_bank_;
    state.mbc5_ram_bank = mbc5_ram_bank_;
    state.ram = ram_;
    state.rtc_regs = rtc_regs_;
    state.rtc_latched = rtc_latched_;
    state.rtc_anchor_time = rtc_anchor_time_;
    return state;
}

void Cartridge::RestoreState(const CartridgeState &state) noexcept
{
    ram_enabled_ = state.ram_enabled;
    rom_bank_low_ = state.rom_bank_low;
    bank_high_ = state.bank_high;
    mode_ = state.mode;
    mbc2_rom_bank_ = state.mbc2_rom_bank;
    mbc3_rom_bank_ = state.mbc3_rom_bank;
    mbc3_ram_rtc_select_ = state.mbc3_ram_rtc_select;
    rtc_latch_armed_ = state.rtc_latch_armed;
    mbc5_rom_bank_ = state.mbc5_rom_bank;
    mbc5_ram_bank_ = state.mbc5_ram_bank;
    if (state.ram.size() == ram_.size())
    {
        std::copy(state.ram.begin(), state.ram.end(), ram_.begin());
    }
    rtc_regs_ = state.rtc_regs;
    rtc_latched_ = state.rtc_latched;
    rtc_anchor_time_ = state.rtc_anchor_time;
}

RomIdentity Cartridge::Identity() const noexcept
{
    RomIdentity identity;
    identity.size = rom_.size();
    identity.hash = Fnv1a64(rom_);
    identity.checksum_computed = checksum_.computed;
    identity.checksum_actual = checksum_.actual;
    identity.type = static_cast<Byte>(type_);
    identity.title = title_;
    return identity;
}

std::string Cartridge::GetInfo() const
{
    const std::size_t ramBanks =
        ram_.empty() ? 0 : (ram_.size() + kRamBankSize - 1) / kRamBankSize;
    const auto typeByte = std::to_underlying(type_);
    const auto computed = static_cast<unsigned int>(checksum_.computed);
    const auto actual = static_cast<unsigned int>(checksum_.actual);

    return std::format(
        "Title: {}\n"
        "Type: {} (0x{:02X})\n"
        "Checksum: computed=0x{:02X} actual=0x{:02X} ({})\n"
        "ROM size: {} bytes ({} banks)\n"
        "RAM size: {} bytes ({} banks)\n",
        SanitizeTitle(title_), TypeName(type_), typeByte, computed, actual,
        checksum_.Passed() ? "PASS" : "FAIL", rom_.size(), RomBankCount(),
        ram_.size(), ramBanks);
}
