#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "types.hpp"

// Little-endian binary writer used by the save-state serializer.
class StateWriter
{
public:
    void WriteU8(Byte value);
    void WriteU16(Word value);
    void WriteU32(std::uint32_t value);
    void WriteU64(std::uint64_t value);
    void WriteI64(std::int64_t value);
    void WriteBool(bool value);
    void WriteBytes(std::span<const Byte> bytes);
    void WriteString(std::string_view value);

    [[nodiscard]] const std::vector<Byte> &Data() const noexcept { return data_; }
    [[nodiscard]] std::vector<Byte> TakeData() noexcept { return std::move(data_); }

private:
    std::vector<Byte> data_;
};

// Bounds-checked little-endian reader with sticky failure state.
class StateReader
{
public:
    explicit StateReader(std::span<const Byte> data) noexcept;

    [[nodiscard]] Byte ReadU8() noexcept;
    [[nodiscard]] Word ReadU16() noexcept;
    [[nodiscard]] std::uint32_t ReadU32() noexcept;
    [[nodiscard]] std::uint64_t ReadU64() noexcept;
    [[nodiscard]] std::int64_t ReadI64() noexcept;
    [[nodiscard]] bool ReadBool() noexcept;
    bool ReadBytes(std::span<Byte> out) noexcept;
    [[nodiscard]] std::string ReadString() noexcept;
    [[nodiscard]] std::span<const Byte> ReadSubspan(std::size_t length) noexcept;

    [[nodiscard]] bool Ok() const noexcept { return ok_; }
    [[nodiscard]] bool AtEnd() const noexcept { return pos_ == data_.size(); }
    [[nodiscard]] std::size_t Remaining() const noexcept { return data_.size() - pos_; }
    [[nodiscard]] const std::string &Error() const noexcept { return error_; }
    void Fail(std::string message) noexcept;

private:
    [[nodiscard]] bool Ensure(std::size_t count) noexcept;

    std::span<const Byte> data_;
    std::size_t pos_ = 0;
    bool ok_ = true;
    std::string error_;
};

// Plain snapshot structures for every piece of mutable machine state.

struct CpuState
{
    Word sp = 0;
    Word pc = 0;
    Byte a = 0;
    Byte b = 0;
    Byte c = 0;
    Byte d = 0;
    Byte e = 0;
    Byte f = 0;
    Byte h = 0;
    Byte l = 0;
    bool ime = false;
    bool halted = false;
    bool stopped = false;
    bool ei_pending = false;
    bool halt_bug = false;
};

struct TimerState
{
    Word divider = 0;
    Byte tima = 0;
    Byte tma = 0;
    Byte tac = 0;
    bool reload_pending = false;
    Byte reload_delay = 0;
    bool reload_cycle = false;
};

struct JoypadState
{
    Byte select = 0x30;
    Byte pressed = 0;
    bool previous_low = false;
};

struct CartridgeState
{
    bool ram_enabled = false;
    Byte rom_bank_low = 1;
    Byte bank_high = 0;
    Byte mode = 0;
    Byte mbc2_rom_bank = 1;
    Byte mbc3_rom_bank = 1;
    Byte mbc3_ram_rtc_select = 0;
    bool rtc_latch_armed = false;
    Word mbc5_rom_bank = 0;
    Byte mbc5_ram_bank = 0;
    std::vector<Byte> ram;
    // Live and latched RTC registers: seconds, minutes, hours, day low, day high.
    std::array<Byte, 5> rtc_regs{};
    std::array<Byte, 5> rtc_latched{};
    // Wall-clock epoch second corresponding to rtc_regs.
    std::int64_t rtc_anchor_time = 0;
};

struct PpuSpriteState
{
    Byte x = 0;
    Byte tile = 0;
    Byte flags = 0;
    Byte row = 0;
    Byte oam_index = 0;
    Byte height = 8;
};

struct PpuState
{
    Byte lcdc = 0x91;
    Byte stat = 0x85;
    Byte scy = 0;
    Byte scx = 0;
    Byte ly = 0;
    Byte lyc = 0;
    Byte bgp = 0xFC;
    Byte obp0 = 0xFF;
    Byte obp1 = 0xFF;
    Byte wy = 0;
    Byte wx = 0;
    Byte mode = 2;
    std::uint32_t dots = 0;
    Byte window_line = 0;
    bool frame_complete = false;
    bool lyc_coincidence = false;
    bool stat_line = false;
    bool first_line_after_enable = false;
    bool ly_incremented = false;
    std::array<PpuSpriteState, 10> selected_sprites{};
    std::uint32_t selected_sprite_count = 0;
    std::array<std::uint32_t, 160> pixel_due{};
    std::uint32_t next_pixel = 0;
    std::uint32_t mode3_end = 0;
    Byte render_line = 0;
    bool window_shown_this_line = false;
    std::array<Byte, 160 * 144> framebuffer{};
};

struct ApuPulseState
{
    Byte sweep = 0;
    Byte duty_length = 0;
    Byte envelope = 0;
    Byte frequency_low = 0;
    Byte control = 0;
    unsigned length_counter = 0;
    unsigned frequency = 0;
    unsigned timer = 0;
    unsigned duty_position = 0;
    unsigned volume = 0;
    unsigned envelope_timer = 0;
    unsigned sweep_timer = 0;
    unsigned sweep_shadow = 0;
    bool length_enable = false;
    bool enabled = false;
    bool dac_enabled = false;
    bool sweep_enabled = false;
};

struct ApuWaveState
{
    Byte dac = 0;
    Byte length_load = 0;
    Byte volume = 0;
    Byte frequency_low = 0;
    Byte control = 0;
    unsigned length_counter = 0;
    unsigned frequency = 0;
    unsigned timer = 0;
    unsigned position = 0;
    unsigned sample_buffer = 0;
    bool length_enable = false;
    bool enabled = false;
    bool dac_enabled = false;
};

struct ApuNoiseState
{
    Byte length_load = 0;
    Byte envelope = 0;
    Byte polynomial = 0;
    Byte control = 0;
    unsigned length_counter = 0;
    unsigned timer = 0;
    unsigned volume = 0;
    unsigned envelope_timer = 0;
    Word lfsr = 0x7FFF;
    bool length_enable = false;
    bool enabled = false;
    bool dac_enabled = false;
};

struct ApuState
{
    std::uint64_t sample_accumulator = 0;
    unsigned frame_timer = 0;
    unsigned frame_step = 0;
    bool powered = false;
    bool recording = true;
    Byte nr50 = 0;
    Byte nr51 = 0;
    std::array<Byte, 16> wave_ram{};
    ApuPulseState pulse1;
    ApuPulseState pulse2;
    ApuWaveState wave;
    ApuNoiseState noise;
};

struct BusState
{
    std::array<Byte, 0x2000> vram{};
    std::array<Byte, 0x2000> wram{};
    std::array<Byte, 0xA0> oam{};
    std::array<Byte, 0x7F> hram{};
    std::array<Byte, 0x80> io{};
    Byte interrupt_enable = 0;
    Byte interrupt_flags = 0;
    Byte serial_data = 0;
    Byte serial_control = 0;
    Byte serial_bits_remaining = 0;
    unsigned serial_clock_countdown = 0;
    Byte dma_register = 0;
    bool dma_active = false;
    Byte dma_startup_mcycles = 0;
    Word dma_index = 0;
    Byte dma_accumulator = 0;
    bool boot_rom_enabled = false;
    std::string serial_output;
    PpuState ppu;
    TimerState timer;
    JoypadState joypad;
    ApuState apu;
    CartridgeState cartridge;
};

// Identity data embedded in a save state to reject loading into a different ROM.
struct RomIdentity
{
    std::uint64_t size = 0;
    std::uint64_t hash = 0;
    Byte checksum_computed = 0;
    Byte checksum_actual = 0;
    Byte type = 0;
    std::string title;
};

struct SystemState
{
    RomIdentity rom;
    CpuState cpu;
    BusState bus;
    std::uint64_t instruction_count = 0;
};

inline constexpr std::size_t kSaveStateMagicSize = 8;
inline constexpr std::uint32_t kSaveStateFormatVersion = 1;

// Serialize a complete SystemState into a versioned, checksummed binary blob.
[[nodiscard]] std::vector<Byte> SerializeState(const SystemState &state);

// Deserialize and structurally validate a state blob. Returns an error and no
// state on malformed/truncated/unsupported input.
[[nodiscard]] std::expected<SystemState, std::string>
DeserializeState(std::span<const Byte> data);
