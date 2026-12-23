#include "state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

constexpr std::array<Byte, kSaveStateMagicSize> kMagic{
    'L', 'B', 'S', 'V', '\r', '\n', 0x1A, '\n'};
constexpr std::uint16_t kSectionVersion = 1;
constexpr std::size_t kHeaderSize = kSaveStateMagicSize + sizeof(std::uint32_t);
constexpr std::size_t kChecksumSize = sizeof(std::uint64_t);
constexpr std::size_t kMaxSerialOutput = 16u * 1024u * 1024u;
constexpr std::size_t kMaxCartridgeRam = 16u * 1024u * 1024u;
constexpr std::uint32_t kMaxPpuDots = 456;
constexpr std::uint32_t kMaxPpuLy = 154;

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

[[nodiscard]] std::uint64_t Fnv1a64(std::span<const Byte> data) noexcept
{
    std::uint64_t hash = kFnvOffset;
    for (const Byte value : data)
    {
        hash ^= static_cast<std::uint64_t>(value);
        hash *= kFnvPrime;
    }
    return hash;
}

[[nodiscard]] std::uint64_t ReadLe64(std::span<const Byte> data) noexcept
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < 8; ++i)
    {
        value |= static_cast<std::uint64_t>(data[i]) << (i * 8u);
    }
    return value;
}

[[nodiscard]] std::uint32_t ReadLe32(std::span<const Byte> data) noexcept
{
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i)
    {
        value |= static_cast<std::uint32_t>(data[i]) << (i * 8u);
    }
    return value;
}

void AppendSection(StateWriter &out, std::string_view tag, std::uint16_t version,
                   std::vector<Byte> payload)
{
    out.WriteBytes(std::span<const Byte>(
        reinterpret_cast<const Byte *>(tag.data()), tag.size()));
    out.WriteU16(version);
    out.WriteU32(static_cast<std::uint32_t>(payload.size()));
    out.WriteBytes(payload);
}

[[nodiscard]] bool CheckSectionVersion(std::string_view tag, std::uint16_t version,
                                       std::string &error)
{
    if (version == kSectionVersion)
    {
        return true;
    }
    error = std::format("unsupported {} section version {} (expected {})", tag,
                        version, kSectionVersion);
    return false;
}

void WritePulseState(StateWriter &out, const ApuPulseState &pulse)
{
    out.WriteU8(pulse.sweep);
    out.WriteU8(pulse.duty_length);
    out.WriteU8(pulse.envelope);
    out.WriteU8(pulse.frequency_low);
    out.WriteU8(pulse.control);
    out.WriteU32(pulse.length_counter);
    out.WriteU32(pulse.frequency);
    out.WriteU32(pulse.timer);
    out.WriteU32(pulse.duty_position);
    out.WriteU32(pulse.volume);
    out.WriteU32(pulse.envelope_timer);
    out.WriteU32(pulse.sweep_timer);
    out.WriteU32(pulse.sweep_shadow);
    out.WriteBool(pulse.length_enable);
    out.WriteBool(pulse.enabled);
    out.WriteBool(pulse.dac_enabled);
    out.WriteBool(pulse.sweep_enabled);
}

ApuPulseState ReadPulseState(StateReader &in) noexcept
{
    ApuPulseState pulse;
    pulse.sweep = in.ReadU8();
    pulse.duty_length = in.ReadU8();
    pulse.envelope = in.ReadU8();
    pulse.frequency_low = in.ReadU8();
    pulse.control = in.ReadU8();
    pulse.length_counter = in.ReadU32();
    pulse.frequency = in.ReadU32();
    pulse.timer = in.ReadU32();
    pulse.duty_position = in.ReadU32();
    pulse.volume = in.ReadU32();
    pulse.envelope_timer = in.ReadU32();
    pulse.sweep_timer = in.ReadU32();
    pulse.sweep_shadow = in.ReadU32();
    pulse.length_enable = in.ReadBool();
    pulse.enabled = in.ReadBool();
    pulse.dac_enabled = in.ReadBool();
    pulse.sweep_enabled = in.ReadBool();
    return pulse;
}

void WriteApuState(StateWriter &out, const ApuState &apu)
{
    out.WriteU64(apu.sample_accumulator);
    out.WriteU32(apu.frame_timer);
    out.WriteU32(apu.frame_step);
    out.WriteBool(apu.powered);
    out.WriteBool(apu.recording);
    out.WriteU8(apu.nr50);
    out.WriteU8(apu.nr51);
    out.WriteBytes(apu.wave_ram);
    WritePulseState(out, apu.pulse1);
    WritePulseState(out, apu.pulse2);
    out.WriteU8(apu.wave.dac);
    out.WriteU8(apu.wave.length_load);
    out.WriteU8(apu.wave.volume);
    out.WriteU8(apu.wave.frequency_low);
    out.WriteU8(apu.wave.control);
    out.WriteU32(apu.wave.length_counter);
    out.WriteU32(apu.wave.frequency);
    out.WriteU32(apu.wave.timer);
    out.WriteU32(apu.wave.position);
    out.WriteU32(apu.wave.sample_buffer);
    out.WriteBool(apu.wave.length_enable);
    out.WriteBool(apu.wave.enabled);
    out.WriteBool(apu.wave.dac_enabled);
    out.WriteU8(apu.noise.length_load);
    out.WriteU8(apu.noise.envelope);
    out.WriteU8(apu.noise.polynomial);
    out.WriteU8(apu.noise.control);
    out.WriteU32(apu.noise.length_counter);
    out.WriteU32(apu.noise.timer);
    out.WriteU32(apu.noise.volume);
    out.WriteU32(apu.noise.envelope_timer);
    out.WriteU16(apu.noise.lfsr);
    out.WriteBool(apu.noise.length_enable);
    out.WriteBool(apu.noise.enabled);
    out.WriteBool(apu.noise.dac_enabled);
}

ApuState ReadApuState(StateReader &in) noexcept
{
    ApuState apu;
    apu.sample_accumulator = in.ReadU64();
    apu.frame_timer = in.ReadU32();
    apu.frame_step = in.ReadU32();
    apu.powered = in.ReadBool();
    apu.recording = in.ReadBool();
    apu.nr50 = in.ReadU8();
    apu.nr51 = in.ReadU8();
    in.ReadBytes(apu.wave_ram);
    apu.pulse1 = ReadPulseState(in);
    apu.pulse2 = ReadPulseState(in);
    apu.wave.dac = in.ReadU8();
    apu.wave.length_load = in.ReadU8();
    apu.wave.volume = in.ReadU8();
    apu.wave.frequency_low = in.ReadU8();
    apu.wave.control = in.ReadU8();
    apu.wave.length_counter = in.ReadU32();
    apu.wave.frequency = in.ReadU32();
    apu.wave.timer = in.ReadU32();
    apu.wave.position = in.ReadU32();
    apu.wave.sample_buffer = in.ReadU32();
    apu.wave.length_enable = in.ReadBool();
    apu.wave.enabled = in.ReadBool();
    apu.wave.dac_enabled = in.ReadBool();
    apu.noise.length_load = in.ReadU8();
    apu.noise.envelope = in.ReadU8();
    apu.noise.polynomial = in.ReadU8();
    apu.noise.control = in.ReadU8();
    apu.noise.length_counter = in.ReadU32();
    apu.noise.timer = in.ReadU32();
    apu.noise.volume = in.ReadU32();
    apu.noise.envelope_timer = in.ReadU32();
    apu.noise.lfsr = in.ReadU16();
    apu.noise.length_enable = in.ReadBool();
    apu.noise.enabled = in.ReadBool();
    apu.noise.dac_enabled = in.ReadBool();
    return apu;
}

} // namespace

void StateWriter::WriteU8(Byte value)
{
    data_.push_back(value);
}

void StateWriter::WriteU16(Word value)
{
    data_.push_back(static_cast<Byte>(value & 0xFFu));
    data_.push_back(static_cast<Byte>((value >> 8) & 0xFFu));
}

void StateWriter::WriteU32(std::uint32_t value)
{
    for (std::size_t i = 0; i < 4; ++i)
    {
        data_.push_back(static_cast<Byte>((value >> (i * 8u)) & 0xFFu));
    }
}

void StateWriter::WriteU64(std::uint64_t value)
{
    for (std::size_t i = 0; i < 8; ++i)
    {
        data_.push_back(static_cast<Byte>((value >> (i * 8u)) & 0xFFu));
    }
}

void StateWriter::WriteI64(std::int64_t value)
{
    WriteU64(static_cast<std::uint64_t>(value));
}

void StateWriter::WriteBool(bool value)
{
    WriteU8(value ? Byte{1} : Byte{0});
}

void StateWriter::WriteBytes(std::span<const Byte> bytes)
{
    data_.insert(data_.end(), bytes.begin(), bytes.end());
}

void StateWriter::WriteString(std::string_view value)
{
    WriteU32(static_cast<std::uint32_t>(value.size()));
    data_.insert(data_.end(), value.begin(), value.end());
}

StateReader::StateReader(std::span<const Byte> data) noexcept : data_(data) {}

bool StateReader::Ensure(std::size_t count) noexcept
{
    if (!ok_)
    {
        return false;
    }
    if (count > Remaining())
    {
        Fail("unexpected end of save state data");
        return false;
    }
    return true;
}

void StateReader::Fail(std::string message) noexcept
{
    if (ok_)
    {
        ok_ = false;
        error_ = std::move(message);
    }
}

Byte StateReader::ReadU8() noexcept
{
    if (!Ensure(1))
    {
        return 0;
    }
    return data_[pos_++];
}

Word StateReader::ReadU16() noexcept
{
    if (!Ensure(2))
    {
        return 0;
    }
    const Word value = static_cast<Word>(
        static_cast<Word>(data_[pos_]) |
        (static_cast<Word>(data_[pos_ + 1]) << 8));
    pos_ += 2;
    return value;
}

std::uint32_t StateReader::ReadU32() noexcept
{
    if (!Ensure(4))
    {
        return 0;
    }
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i)
    {
        value |= static_cast<std::uint32_t>(data_[pos_ + i]) << (i * 8u);
    }
    pos_ += 4;
    return value;
}

std::uint64_t StateReader::ReadU64() noexcept
{
    if (!Ensure(8))
    {
        return 0;
    }
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < 8; ++i)
    {
        value |= static_cast<std::uint64_t>(data_[pos_ + i]) << (i * 8u);
    }
    pos_ += 8;
    return value;
}

std::int64_t StateReader::ReadI64() noexcept
{
    return static_cast<std::int64_t>(ReadU64());
}

bool StateReader::ReadBool() noexcept
{
    const Byte value = ReadU8();
    if (!ok_)
    {
        return false;
    }
    if (value > 1)
    {
        Fail("invalid boolean value");
        return false;
    }
    return value != 0;
}

bool StateReader::ReadBytes(std::span<Byte> out) noexcept
{
    if (!Ensure(out.size()))
    {
        return false;
    }
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        out[i] = data_[pos_ + i];
    }
    pos_ += out.size();
    return true;
}

std::string StateReader::ReadString() noexcept
{
    const std::uint32_t length = ReadU32();
    if (!ok_)
    {
        return {};
    }
    if (length > kMaxSerialOutput || static_cast<std::size_t>(length) > Remaining())
    {
        Fail("invalid string length");
        return {};
    }
    std::string value(reinterpret_cast<const char *>(data_.data() + pos_), length);
    pos_ += length;
    return value;
}

std::span<const Byte> StateReader::ReadSubspan(std::size_t length) noexcept
{
    if (!Ensure(length))
    {
        return {};
    }
    const std::span<const Byte> result = data_.subspan(pos_, length);
    pos_ += length;
    return result;
}

std::vector<Byte> SerializeState(const SystemState &state)
{
    StateWriter out;
    out.WriteBytes(kMagic);
    out.WriteU32(kSaveStateFormatVersion);

    {
        StateWriter payload;
        payload.WriteU64(state.rom.size);
        payload.WriteU64(state.rom.hash);
        payload.WriteU8(state.rom.checksum_computed);
        payload.WriteU8(state.rom.checksum_actual);
        payload.WriteU8(state.rom.type);
        payload.WriteString(state.rom.title);
        AppendSection(out, "ROM ", kSectionVersion, payload.TakeData());
    }

    {
        StateWriter payload;
        payload.WriteU16(state.cpu.sp);
        payload.WriteU16(state.cpu.pc);
        payload.WriteU8(state.cpu.a);
        payload.WriteU8(state.cpu.b);
        payload.WriteU8(state.cpu.c);
        payload.WriteU8(state.cpu.d);
        payload.WriteU8(state.cpu.e);
        payload.WriteU8(state.cpu.f);
        payload.WriteU8(state.cpu.h);
        payload.WriteU8(state.cpu.l);
        payload.WriteBool(state.cpu.ime);
        payload.WriteBool(state.cpu.halted);
        payload.WriteBool(state.cpu.stopped);
        payload.WriteBool(state.cpu.ei_pending);
        payload.WriteBool(state.cpu.halt_bug);
        AppendSection(out, "CPU ", kSectionVersion, payload.TakeData());
    }

    {
        StateWriter payload;
        payload.WriteU64(state.instruction_count);
        AppendSection(out, "SYS ", kSectionVersion, payload.TakeData());
    }

    {
        StateWriter payload;
        const BusState &bus = state.bus;
        payload.WriteBytes(bus.vram);
        payload.WriteBytes(bus.wram);
        payload.WriteBytes(bus.oam);
        payload.WriteBytes(bus.hram);
        payload.WriteBytes(bus.io);
        payload.WriteU8(bus.interrupt_enable);
        payload.WriteU8(bus.interrupt_flags);
        payload.WriteU8(bus.serial_data);
        payload.WriteU8(bus.serial_control);
        payload.WriteU8(bus.serial_bits_remaining);
        payload.WriteU32(bus.serial_clock_countdown);
        payload.WriteU8(bus.dma_register);
        payload.WriteBool(bus.dma_active);
        payload.WriteU8(bus.dma_startup_mcycles);
        payload.WriteU16(bus.dma_index);
        payload.WriteU8(bus.dma_accumulator);
        payload.WriteBool(bus.boot_rom_enabled);
        payload.WriteString(bus.serial_output);
        AppendSection(out, "BUS ", kSectionVersion, payload.TakeData());
    }

    {
        StateWriter payload;
        const PpuState &ppu = state.bus.ppu;
        payload.WriteU8(ppu.lcdc);
        payload.WriteU8(ppu.stat);
        payload.WriteU8(ppu.scy);
        payload.WriteU8(ppu.scx);
        payload.WriteU8(ppu.ly);
        payload.WriteU8(ppu.lyc);
        payload.WriteU8(ppu.bgp);
        payload.WriteU8(ppu.obp0);
        payload.WriteU8(ppu.obp1);
        payload.WriteU8(ppu.wy);
        payload.WriteU8(ppu.wx);
        payload.WriteU8(ppu.mode);
        payload.WriteU32(ppu.dots);
        payload.WriteU8(ppu.window_line);
        payload.WriteBool(ppu.frame_complete);
        payload.WriteBool(ppu.lyc_coincidence);
        payload.WriteBool(ppu.stat_line);
        payload.WriteBool(ppu.first_line_after_enable);
        payload.WriteBool(ppu.ly_incremented);
        payload.WriteU32(ppu.selected_sprite_count);
        for (const PpuSpriteState &sprite : ppu.selected_sprites)
        {
            payload.WriteU8(sprite.x);
            payload.WriteU8(sprite.tile);
            payload.WriteU8(sprite.flags);
            payload.WriteU8(sprite.row);
            payload.WriteU8(sprite.oam_index);
            payload.WriteU8(sprite.height);
        }
        for (const std::uint32_t due : ppu.pixel_due)
        {
            payload.WriteU32(due);
        }
        payload.WriteU32(ppu.next_pixel);
        payload.WriteU32(ppu.mode3_end);
        payload.WriteU8(ppu.render_line);
        payload.WriteBool(ppu.window_shown_this_line);
        payload.WriteBytes(ppu.framebuffer);
        AppendSection(out, "PPU ", kSectionVersion, payload.TakeData());
    }

    {
        StateWriter payload;
        const TimerState &timer = state.bus.timer;
        payload.WriteU16(timer.divider);
        payload.WriteU8(timer.tima);
        payload.WriteU8(timer.tma);
        payload.WriteU8(timer.tac);
        payload.WriteBool(timer.reload_pending);
        payload.WriteU8(timer.reload_delay);
        payload.WriteBool(timer.reload_cycle);
        AppendSection(out, "TIME", kSectionVersion, payload.TakeData());
    }

    {
        StateWriter payload;
        const JoypadState &joypad = state.bus.joypad;
        payload.WriteU8(joypad.select);
        payload.WriteU8(joypad.pressed);
        payload.WriteBool(joypad.previous_low);
        AppendSection(out, "JOY ", kSectionVersion, payload.TakeData());
    }

    {
        StateWriter payload;
        WriteApuState(payload, state.bus.apu);
        AppendSection(out, "APU ", kSectionVersion, payload.TakeData());
    }

    {
        StateWriter payload;
        const CartridgeState &cart = state.bus.cartridge;
        payload.WriteBool(cart.ram_enabled);
        payload.WriteU8(cart.rom_bank_low);
        payload.WriteU8(cart.bank_high);
        payload.WriteU8(cart.mode);
        payload.WriteU8(cart.mbc2_rom_bank);
        payload.WriteU8(cart.mbc3_rom_bank);
        payload.WriteU8(cart.mbc3_ram_rtc_select);
        payload.WriteBool(cart.rtc_latch_armed);
        payload.WriteU16(cart.mbc5_rom_bank);
        payload.WriteU8(cart.mbc5_ram_bank);
        payload.WriteU32(static_cast<std::uint32_t>(cart.ram.size()));
        payload.WriteBytes(cart.ram);
        payload.WriteBytes(cart.rtc_regs);
        payload.WriteBytes(cart.rtc_latched);
        payload.WriteI64(cart.rtc_anchor_time);
        AppendSection(out, "CART", kSectionVersion, payload.TakeData());
    }

    const std::uint64_t checksum = Fnv1a64(out.Data());
    out.WriteU64(checksum);
    return out.TakeData();
}

std::expected<SystemState, std::string>
DeserializeState(std::span<const Byte> data)
{
    if (data.size() < kHeaderSize + kChecksumSize)
    {
        return std::unexpected("save state is truncated (too small)");
    }

    for (std::size_t i = 0; i < kMagic.size(); ++i)
    {
        if (data[i] != kMagic[i])
        {
            return std::unexpected("not a lameboy save state (bad magic)");
        }
    }

    const std::uint32_t version = ReadLe32(data.subspan(kSaveStateMagicSize, 4));
    if (version != kSaveStateFormatVersion)
    {
        return std::unexpected(std::format(
            "unsupported save state version {} (expected {})", version,
            kSaveStateFormatVersion));
    }

    const std::size_t bodyEnd = data.size() - kChecksumSize;
    const std::uint64_t storedChecksum = ReadLe64(data.subspan(bodyEnd));
    const std::uint64_t computedChecksum = Fnv1a64(data.subspan(0, bodyEnd));
    if (storedChecksum != computedChecksum)
    {
        return std::unexpected("save state is corrupt (checksum mismatch)");
    }

    SystemState state;
    bool seenRom = false;
    bool seenCpu = false;
    bool seenSys = false;
    bool seenBus = false;
    bool seenPpu = false;
    bool seenTime = false;
    bool seenJoy = false;
    bool seenApu = false;
    bool seenCart = false;

    StateReader reader(data.subspan(kHeaderSize, bodyEnd - kHeaderSize));
    while (reader.Remaining() > 0)
    {
        const std::span<const Byte> tagBytes = reader.ReadSubspan(4);
        if (!reader.Ok())
        {
            return std::unexpected(reader.Error());
        }
        const std::string_view tag(reinterpret_cast<const char *>(tagBytes.data()),
                                   tagBytes.size());
        const std::uint16_t sectionVersion = reader.ReadU16();
        const std::uint32_t payloadLength = reader.ReadU32();
        if (!reader.Ok())
        {
            return std::unexpected(reader.Error());
        }
        const std::span<const Byte> payload = reader.ReadSubspan(payloadLength);
        if (!reader.Ok())
        {
            return std::unexpected(
                std::format("section {} is truncated", tag));
        }

        std::string versionError;
        if (!CheckSectionVersion(tag, sectionVersion, versionError))
        {
            return std::unexpected(versionError);
        }

        StateReader section(payload);
        if (tag == "ROM ")
        {
            if (seenRom)
            {
                return std::unexpected("duplicate ROM section in save state");
            }
            seenRom = true;
            state.rom.size = section.ReadU64();
            state.rom.hash = section.ReadU64();
            state.rom.checksum_computed = section.ReadU8();
            state.rom.checksum_actual = section.ReadU8();
            state.rom.type = section.ReadU8();
            state.rom.title = section.ReadString();
        }
        else if (tag == "CPU ")
        {
            if (seenCpu)
            {
                return std::unexpected("duplicate CPU section in save state");
            }
            seenCpu = true;
            state.cpu.sp = section.ReadU16();
            state.cpu.pc = section.ReadU16();
            state.cpu.a = section.ReadU8();
            state.cpu.b = section.ReadU8();
            state.cpu.c = section.ReadU8();
            state.cpu.d = section.ReadU8();
            state.cpu.e = section.ReadU8();
            state.cpu.f = section.ReadU8();
            state.cpu.h = section.ReadU8();
            state.cpu.l = section.ReadU8();
            state.cpu.ime = section.ReadBool();
            state.cpu.halted = section.ReadBool();
            state.cpu.stopped = section.ReadBool();
            state.cpu.ei_pending = section.ReadBool();
            state.cpu.halt_bug = section.ReadBool();
        }
        else if (tag == "SYS ")
        {
            if (seenSys)
            {
                return std::unexpected("duplicate SYS section in save state");
            }
            seenSys = true;
            state.instruction_count = section.ReadU64();
        }
        else if (tag == "BUS ")
        {
            if (seenBus)
            {
                return std::unexpected("duplicate BUS section in save state");
            }
            seenBus = true;
            BusState &bus = state.bus;
            section.ReadBytes(bus.vram);
            section.ReadBytes(bus.wram);
            section.ReadBytes(bus.oam);
            section.ReadBytes(bus.hram);
            section.ReadBytes(bus.io);
            bus.interrupt_enable = section.ReadU8();
            bus.interrupt_flags = section.ReadU8();
            bus.serial_data = section.ReadU8();
            bus.serial_control = section.ReadU8();
            bus.serial_bits_remaining = section.ReadU8();
            bus.serial_clock_countdown = section.ReadU32();
            bus.dma_register = section.ReadU8();
            bus.dma_active = section.ReadBool();
            bus.dma_startup_mcycles = section.ReadU8();
            bus.dma_index = section.ReadU16();
            bus.dma_accumulator = section.ReadU8();
            bus.boot_rom_enabled = section.ReadBool();
            bus.serial_output = section.ReadString();
            if (section.Ok())
            {
                if (bus.dma_index > 0xA0)
                {
                    section.Fail("invalid OAM DMA index");
                }
                else if (bus.dma_startup_mcycles > 1)
                {
                    section.Fail("invalid OAM DMA startup delay");
                }
                else if (bus.dma_accumulator >= 4)
                {
                    section.Fail("invalid OAM DMA accumulator");
                }
                else if (bus.serial_bits_remaining > 8)
                {
                    section.Fail("invalid serial bit counter");
                }
                else if (bus.serial_clock_countdown >= 512)
                {
                    section.Fail("invalid serial clock phase");
                }
            }
        }
        else if (tag == "PPU ")
        {
            if (seenPpu)
            {
                return std::unexpected("duplicate PPU section in save state");
            }
            seenPpu = true;
            PpuState &ppu = state.bus.ppu;
            ppu.lcdc = section.ReadU8();
            ppu.stat = section.ReadU8();
            ppu.scy = section.ReadU8();
            ppu.scx = section.ReadU8();
            ppu.ly = section.ReadU8();
            ppu.lyc = section.ReadU8();
            ppu.bgp = section.ReadU8();
            ppu.obp0 = section.ReadU8();
            ppu.obp1 = section.ReadU8();
            ppu.wy = section.ReadU8();
            ppu.wx = section.ReadU8();
            ppu.mode = section.ReadU8();
            ppu.dots = section.ReadU32();
            ppu.window_line = section.ReadU8();
            ppu.frame_complete = section.ReadBool();
            ppu.lyc_coincidence = section.ReadBool();
            ppu.stat_line = section.ReadBool();
            ppu.first_line_after_enable = section.ReadBool();
            ppu.ly_incremented = section.ReadBool();
            ppu.selected_sprite_count = section.ReadU32();
            for (PpuSpriteState &sprite : ppu.selected_sprites)
            {
                sprite.x = section.ReadU8();
                sprite.tile = section.ReadU8();
                sprite.flags = section.ReadU8();
                sprite.row = section.ReadU8();
                sprite.oam_index = section.ReadU8();
                sprite.height = section.ReadU8();
            }
            for (std::uint32_t &due : ppu.pixel_due)
            {
                due = section.ReadU32();
            }
            ppu.next_pixel = section.ReadU32();
            ppu.mode3_end = section.ReadU32();
            ppu.render_line = section.ReadU8();
            ppu.window_shown_this_line = section.ReadBool();
            section.ReadBytes(ppu.framebuffer);
            if (section.Ok())
            {
                if (ppu.mode > 3)
                {
                    section.Fail("invalid PPU mode");
                }
                else if (ppu.dots >= kMaxPpuDots)
                {
                    section.Fail("invalid PPU dot count");
                }
                else if (ppu.ly >= kMaxPpuLy)
                {
                    section.Fail("invalid PPU LY value");
                }
                else if (ppu.selected_sprite_count > ppu.selected_sprites.size())
                {
                    section.Fail("invalid PPU sprite count");
                }
                else if (ppu.next_pixel > 160 || ppu.mode3_end > kMaxPpuDots)
                {
                    section.Fail("invalid PPU rendering position");
                }
                else if (ppu.render_line >= kMaxPpuLy)
                {
                    section.Fail("invalid PPU render line");
                }
            }
        }
        else if (tag == "TIME")
        {
            if (seenTime)
            {
                return std::unexpected("duplicate TIME section in save state");
            }
            seenTime = true;
            state.bus.timer.divider = section.ReadU16();
            state.bus.timer.tima = section.ReadU8();
            state.bus.timer.tma = section.ReadU8();
            state.bus.timer.tac = section.ReadU8();
            state.bus.timer.reload_pending = section.ReadBool();
            state.bus.timer.reload_delay = section.ReadU8();
            state.bus.timer.reload_cycle = section.ReadBool();
            if (section.Ok() &&
                (state.bus.timer.reload_delay > 4 ||
                 (!state.bus.timer.reload_pending && state.bus.timer.reload_delay != 0)))
            {
                section.Fail("invalid timer reload state");
            }
        }
        else if (tag == "JOY ")
        {
            if (seenJoy)
            {
                return std::unexpected("duplicate JOY section in save state");
            }
            seenJoy = true;
            state.bus.joypad.select = section.ReadU8();
            state.bus.joypad.pressed = section.ReadU8();
            state.bus.joypad.previous_low = section.ReadBool();
        }
        else if (tag == "APU ")
        {
            if (seenApu)
            {
                return std::unexpected("duplicate APU section in save state");
            }
            seenApu = true;
            state.bus.apu = ReadApuState(section);
        }
        else if (tag == "CART")
        {
            if (seenCart)
            {
                return std::unexpected("duplicate CART section in save state");
            }
            seenCart = true;
            CartridgeState &cart = state.bus.cartridge;
            cart.ram_enabled = section.ReadBool();
            cart.rom_bank_low = section.ReadU8();
            cart.bank_high = section.ReadU8();
            cart.mode = section.ReadU8();
            cart.mbc2_rom_bank = section.ReadU8();
            cart.mbc3_rom_bank = section.ReadU8();
            cart.mbc3_ram_rtc_select = section.ReadU8();
            cart.rtc_latch_armed = section.ReadBool();
            cart.mbc5_rom_bank = section.ReadU16();
            cart.mbc5_ram_bank = section.ReadU8();
            const std::uint32_t ramSize = section.ReadU32();
            if (section.Ok() && ramSize > kMaxCartridgeRam)
            {
                section.Fail("cartridge RAM size is too large");
            }
            if (section.Ok())
            {
                const std::span<const Byte> ram = section.ReadSubspan(ramSize);
                if (section.Ok())
                {
                    cart.ram.assign(ram.begin(), ram.end());
                }
            }
            section.ReadBytes(cart.rtc_regs);
            section.ReadBytes(cart.rtc_latched);
            cart.rtc_anchor_time = section.ReadI64();
        }
        else
        {
            return std::unexpected(
                std::format("unknown save state section '{}'", tag));
        }

        if (!section.Ok())
        {
            return std::unexpected(
                std::format("invalid {} section: {}", tag, section.Error()));
        }
        if (!section.AtEnd())
        {
            return std::unexpected(std::format(
                "{} section has {} trailing byte(s)", tag, section.Remaining()));
        }
    }

    if (!seenRom || !seenCpu || !seenSys || !seenBus || !seenPpu ||
        !seenTime || !seenJoy || !seenApu || !seenCart)
    {
        return std::unexpected("save state is missing required sections");
    }

    return state;
}
