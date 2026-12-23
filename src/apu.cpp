#include "apu.hpp"

#include <fstream>
#include <string_view>

namespace
{

constexpr Word kSoundOnOffRegister = 0xFF26;
constexpr Word kWaveRamStart = 0xFF30;
constexpr Word kWaveRamEnd = 0xFF3F;

constexpr std::array<std::array<Byte, 8>, 4> kDutyTable{{
    {0, 0, 0, 0, 0, 0, 0, 1}, // 12.5%
    {1, 0, 0, 0, 0, 0, 0, 1}, // 25%
    {1, 0, 0, 0, 0, 1, 1, 1}, // 50%
    {0, 1, 1, 1, 1, 1, 1, 0}, // 75%
}};

constexpr std::size_t kWavHeaderSize = 44;

void StoreLe16(std::span<Byte> bytes, std::size_t offset, std::uint32_t value) noexcept
{
    bytes[offset] = static_cast<Byte>(value & 0xFFu);
    bytes[offset + 1] = static_cast<Byte>((value >> 8) & 0xFFu);
}

void StoreLe32(std::span<Byte> bytes, std::size_t offset, std::uint32_t value) noexcept
{
    bytes[offset] = static_cast<Byte>(value & 0xFFu);
    bytes[offset + 1] = static_cast<Byte>((value >> 8) & 0xFFu);
    bytes[offset + 2] = static_cast<Byte>((value >> 16) & 0xFFu);
    bytes[offset + 3] = static_cast<Byte>((value >> 24) & 0xFFu);
}

void StoreTag(std::span<Byte> bytes, std::size_t offset, std::string_view tag) noexcept
{
    for (std::size_t i = 0; i < tag.size(); ++i)
    {
        bytes[offset + i] = static_cast<Byte>(tag[i]);
    }
}

} // namespace

APU::APU(std::uint32_t sample_rate) noexcept
    : sample_rate_(sample_rate == 0 ? kDefaultSampleRate : sample_rate)
{
    Reset();
}

void APU::Reset() noexcept
{
    PowerOff();
    sample_accumulator_ = 0;
    samples_.clear();
    recording_ = true;
}

void APU::ResetPostBoot() noexcept
{
    Reset();
    powered_ = true;
    nr50_ = 0x77;
    nr51_ = 0xF3;
    pulse1_.duty_length = 0x80;
    pulse1_.envelope = 0xF3;
    pulse1_.dac_enabled = true;
    pulse1_.enabled = true;
}

void APU::PowerOff() noexcept
{
    powered_ = false;
    frame_timer_ = 0;
    frame_step_ = 0;
    nr50_ = 0;
    nr51_ = 0;
    wave_ram_.fill(0);
    pulse1_ = {};
    pulse2_ = {};
    wave_ = {};
    noise_ = {};
    noise_.lfsr = 0x7FFF;
}

void APU::Tick(unsigned cycles) noexcept
{
    for (unsigned cycle = 0; cycle < cycles; ++cycle)
    {
        if (powered_)
        {
            TickPulseTimer(pulse1_);
            TickPulseTimer(pulse2_);
            TickWaveTimer();
            TickNoiseTimer();

            ++frame_timer_;
            if (frame_timer_ >= kFrameSequencerPeriod)
            {
                frame_timer_ -= kFrameSequencerPeriod;
                ClockFrameSequencer();
            }
        }

        sample_accumulator_ += sample_rate_;
        while (sample_accumulator_ >= kClockRate)
        {
            sample_accumulator_ -= kClockRate;
            EmitSample();
        }
    }
}

Byte APU::Read(Word address) const noexcept
{
    if (address >= kWaveRamStart && address <= kWaveRamEnd)
    {
        return wave_ram_[address - kWaveRamStart];
    }

    switch (address)
    {
    case 0xFF10:
        return static_cast<Byte>(0x80 | (pulse1_.sweep & 0x7F));
    case 0xFF11:
        return static_cast<Byte>(0x3F | (pulse1_.duty_length & 0xC0));
    case 0xFF12:
        return pulse1_.envelope;
    case 0xFF13:
        return 0xFF;
    case 0xFF14:
        return static_cast<Byte>(0xBF | (pulse1_.control & 0x40));
    case 0xFF16:
        return static_cast<Byte>(0x3F | (pulse2_.duty_length & 0xC0));
    case 0xFF17:
        return pulse2_.envelope;
    case 0xFF18:
        return 0xFF;
    case 0xFF19:
        return static_cast<Byte>(0xBF | (pulse2_.control & 0x40));
    case 0xFF1A:
        return static_cast<Byte>(0x7F | wave_.dac);
    case 0xFF1B:
        return 0xFF;
    case 0xFF1C:
        return static_cast<Byte>(0x9F | (wave_.volume & 0x60));
    case 0xFF1D:
        return 0xFF;
    case 0xFF1E:
        return static_cast<Byte>(0xBF | (wave_.control & 0x40));
    case 0xFF21:
        return noise_.envelope;
    case 0xFF22:
        return noise_.polynomial;
    case 0xFF23:
        return static_cast<Byte>(0xBF | (noise_.control & 0x40));
    case 0xFF24:
        return nr50_;
    case 0xFF25:
        return nr51_;
    case 0xFF26:
    {
        Byte value = static_cast<Byte>(0x70 | (powered_ ? 0x80 : 0x00));
        if (powered_)
        {
            if (pulse1_.enabled && pulse1_.dac_enabled)
            {
                value = static_cast<Byte>(value | 0x01);
            }
            if (pulse2_.enabled && pulse2_.dac_enabled)
            {
                value = static_cast<Byte>(value | 0x02);
            }
            if (wave_.enabled && wave_.dac_enabled)
            {
                value = static_cast<Byte>(value | 0x04);
            }
            if (noise_.enabled && noise_.dac_enabled)
            {
                value = static_cast<Byte>(value | 0x08);
            }
        }
        return value;
    }
    default:
        return 0xFF;
    }
}

void APU::Write(Word address, Byte value) noexcept
{
    if (address == kSoundOnOffRegister)
    {
        if ((value & 0x80) == 0)
        {
            PowerOff();
            return;
        }
        if (!powered_)
        {
            powered_ = true;
            frame_timer_ = 0;
            frame_step_ = 0;
        }
        return;
    }

    if (!powered_)
    {
        return;
    }

    if (address >= kWaveRamStart && address <= kWaveRamEnd)
    {
        wave_ram_[address - kWaveRamStart] = value;
        return;
    }

    switch (address)
    {
    case 0xFF10:
        pulse1_.sweep = static_cast<Byte>(value & 0x7F);
        break;
    case 0xFF11:
        pulse1_.duty_length = value;
        break;
    case 0xFF12:
        pulse1_.envelope = value;
        pulse1_.dac_enabled = (value & 0xF8) != 0;
        if (!pulse1_.dac_enabled)
        {
            pulse1_.enabled = false;
        }
        break;
    case 0xFF13:
        pulse1_.frequency_low = value;
        pulse1_.frequency =
            (static_cast<unsigned>(pulse1_.control & 0x07) << 8) | pulse1_.frequency_low;
        break;
    case 0xFF14:
        pulse1_.control = static_cast<Byte>(value & 0x47);
        pulse1_.length_enable = (value & 0x40) != 0;
        pulse1_.frequency =
            (static_cast<unsigned>(pulse1_.control & 0x07) << 8) | pulse1_.frequency_low;
        if ((value & 0x80) != 0)
        {
            TriggerPulse(pulse1_, true);
        }
        break;
    case 0xFF16:
        pulse2_.duty_length = value;
        break;
    case 0xFF17:
        pulse2_.envelope = value;
        pulse2_.dac_enabled = (value & 0xF8) != 0;
        if (!pulse2_.dac_enabled)
        {
            pulse2_.enabled = false;
        }
        break;
    case 0xFF18:
        pulse2_.frequency_low = value;
        pulse2_.frequency =
            (static_cast<unsigned>(pulse2_.control & 0x07) << 8) | pulse2_.frequency_low;
        break;
    case 0xFF19:
        pulse2_.control = static_cast<Byte>(value & 0x47);
        pulse2_.length_enable = (value & 0x40) != 0;
        pulse2_.frequency =
            (static_cast<unsigned>(pulse2_.control & 0x07) << 8) | pulse2_.frequency_low;
        if ((value & 0x80) != 0)
        {
            TriggerPulse(pulse2_, false);
        }
        break;
    case 0xFF1A:
        wave_.dac = static_cast<Byte>(value & 0x80);
        wave_.dac_enabled = (value & 0x80) != 0;
        if (!wave_.dac_enabled)
        {
            wave_.enabled = false;
        }
        break;
    case 0xFF1B:
        wave_.length_load = value;
        break;
    case 0xFF1C:
        wave_.volume = static_cast<Byte>(value & 0x60);
        break;
    case 0xFF1D:
        wave_.frequency_low = value;
        wave_.frequency =
            (static_cast<unsigned>(wave_.control & 0x07) << 8) | wave_.frequency_low;
        break;
    case 0xFF1E:
        wave_.control = static_cast<Byte>(value & 0x47);
        wave_.length_enable = (value & 0x40) != 0;
        wave_.frequency =
            (static_cast<unsigned>(wave_.control & 0x07) << 8) | wave_.frequency_low;
        if ((value & 0x80) != 0)
        {
            TriggerWave();
        }
        break;
    case 0xFF20:
        noise_.length_load = static_cast<Byte>(value & 0x3F);
        break;
    case 0xFF21:
        noise_.envelope = value;
        noise_.dac_enabled = (value & 0xF8) != 0;
        if (!noise_.dac_enabled)
        {
            noise_.enabled = false;
        }
        break;
    case 0xFF22:
        noise_.polynomial = value;
        break;
    case 0xFF23:
        noise_.control = static_cast<Byte>(value & 0x40);
        noise_.length_enable = (value & 0x40) != 0;
        if ((value & 0x80) != 0)
        {
            TriggerNoise();
        }
        break;
    case 0xFF24:
        nr50_ = value;
        break;
    case 0xFF25:
        nr51_ = value;
        break;
    default:
        break;
    }
}

std::vector<StereoSample> APU::DrainSamples() noexcept
{
    std::vector<StereoSample> drained;
    drained.swap(samples_);
    return drained;
}

bool APU::SaveWav(const std::filesystem::path &path) const noexcept
{
    return WriteWav(path, samples_, sample_rate_);
}

bool APU::WriteWav(const std::filesystem::path &path, std::span<const StereoSample> samples,
                   std::uint32_t sample_rate) noexcept
{
    const std::uint64_t data_size = static_cast<std::uint64_t>(samples.size()) * 4;
    if (data_size > 0xFFFFFFFFull - 36)
    {
        return false;
    }

    std::array<Byte, kWavHeaderSize> header{};
    StoreTag(header, 0, "RIFF");
    StoreLe32(header, 4, static_cast<std::uint32_t>(36 + data_size));
    StoreTag(header, 8, "WAVE");
    StoreTag(header, 12, "fmt ");
    StoreLe32(header, 16, 16);
    StoreLe16(header, 20, 1); // PCM
    StoreLe16(header, 22, 2); // stereo
    StoreLe32(header, 24, sample_rate);
    StoreLe32(header, 28, static_cast<std::uint32_t>(static_cast<std::uint64_t>(sample_rate) * 4));
    StoreLe16(header, 32, 4);
    StoreLe16(header, 34, 16);
    StoreTag(header, 36, "data");
    StoreLe32(header, 40, static_cast<std::uint32_t>(data_size));

    std::ofstream out(path, std::ios::binary);
    if (!out)
    {
        return false;
    }
    out.write(reinterpret_cast<const char *>(header.data()),
              static_cast<std::streamsize>(header.size()));
    if (!out)
    {
        return false;
    }

    std::array<char, 4> sample_bytes{};
    for (const StereoSample &sample : samples)
    {
        const auto left = static_cast<std::uint16_t>(sample.left);
        const auto right = static_cast<std::uint16_t>(sample.right);
        sample_bytes[0] = static_cast<char>(left & 0xFFu);
        sample_bytes[1] = static_cast<char>((left >> 8) & 0xFFu);
        sample_bytes[2] = static_cast<char>(right & 0xFFu);
        sample_bytes[3] = static_cast<char>((right >> 8) & 0xFFu);
        out.write(sample_bytes.data(), static_cast<std::streamsize>(sample_bytes.size()));
    }
    out.flush();
    return static_cast<bool>(out);
}

void APU::ClockFrameSequencer() noexcept
{
    const unsigned step = frame_step_;
    if ((step & 1u) == 0)
    {
        ClockLength();
    }
    if (step == 2 || step == 6)
    {
        ClockSweep();
    }
    if (step == 7)
    {
        ClockEnvelopes();
    }
    frame_step_ = (step + 1) & 7u;
}

void APU::ClockLength() noexcept
{
    const auto clock_channel = [](auto &channel) noexcept {
        if (channel.enabled && channel.length_enable && channel.length_counter > 0)
        {
            --channel.length_counter;
            if (channel.length_counter == 0)
            {
                channel.enabled = false;
            }
        }
    };
    clock_channel(pulse1_);
    clock_channel(pulse2_);
    clock_channel(wave_);
    clock_channel(noise_);
}

void APU::ClockEnvelopes() noexcept
{
    const auto clock_channel = [](auto &channel) noexcept {
        const unsigned period = channel.envelope & 0x07;
        if (!channel.enabled || period == 0)
        {
            return;
        }
        if (channel.envelope_timer > 0)
        {
            --channel.envelope_timer;
        }
        if (channel.envelope_timer == 0)
        {
            channel.envelope_timer = period;
            if ((channel.envelope & 0x08) != 0)
            {
                if (channel.volume < 15)
                {
                    ++channel.volume;
                }
            }
            else if (channel.volume > 0)
            {
                --channel.volume;
            }
        }
    };
    clock_channel(pulse1_);
    clock_channel(pulse2_);
    clock_channel(noise_);
}

void APU::ClockSweep() noexcept
{
    PulseChannel &channel = pulse1_;
    if (!channel.enabled)
    {
        return;
    }
    if (channel.sweep_timer > 0)
    {
        --channel.sweep_timer;
    }
    if (channel.sweep_timer != 0)
    {
        return;
    }

    const unsigned period = (channel.sweep >> 4) & 0x07;
    const unsigned shift = channel.sweep & 0x07;
    channel.sweep_timer = period != 0 ? period : 8;
    if (!channel.sweep_enabled || period == 0)
    {
        return;
    }

    const unsigned new_frequency = CalculateSweep(channel);
    if (new_frequency > 2047)
    {
        channel.enabled = false;
        return;
    }
    if (shift != 0)
    {
        channel.sweep_shadow = new_frequency;
        channel.frequency = new_frequency;
        if (CalculateSweep(channel) > 2047)
        {
            channel.enabled = false;
        }
    }
}

void APU::TickPulseTimer(PulseChannel &channel) noexcept
{
    if (!channel.enabled)
    {
        return;
    }
    if (channel.timer > 0)
    {
        --channel.timer;
    }
    if (channel.timer == 0)
    {
        channel.timer = (2048 - channel.frequency) * 4;
        channel.duty_position = (channel.duty_position + 1) & 7u;
    }
}

void APU::TickWaveTimer() noexcept
{
    if (!wave_.enabled)
    {
        return;
    }
    if (wave_.timer > 0)
    {
        --wave_.timer;
    }
    if (wave_.timer == 0)
    {
        wave_.timer = (2048 - wave_.frequency) * 2;
        wave_.position = (wave_.position + 1) & 31u;
        wave_.sample_buffer = WaveNibble(wave_.position);
    }
}

void APU::TickNoiseTimer() noexcept
{
    if (!noise_.enabled)
    {
        return;
    }
    if (noise_.timer > 0)
    {
        --noise_.timer;
    }
    if (noise_.timer == 0)
    {
        noise_.timer = NoisePeriod();
        const unsigned xor_bit = (noise_.lfsr & 1u) ^ ((noise_.lfsr >> 1) & 1u);
        noise_.lfsr = static_cast<Word>((noise_.lfsr >> 1) | (xor_bit << 14));
        if ((noise_.polynomial & 0x08) != 0)
        {
            noise_.lfsr = static_cast<Word>((noise_.lfsr & ~(1u << 6)) | (xor_bit << 6));
        }
    }
}

void APU::TriggerPulse(PulseChannel &channel, bool has_sweep) noexcept
{
    channel.enabled = channel.dac_enabled;
    if (channel.length_counter == 0)
    {
        const unsigned load = channel.duty_length & 0x3F;
        channel.length_counter = 64 - load;
    }
    channel.timer = (2048 - channel.frequency) * 4;
    channel.volume = (channel.envelope >> 4) & 0x0F;
    channel.envelope_timer = channel.envelope & 0x07;

    if (has_sweep)
    {
        const unsigned period = (channel.sweep >> 4) & 0x07;
        const unsigned shift = channel.sweep & 0x07;
        channel.sweep_shadow = channel.frequency;
        channel.sweep_timer = period != 0 ? period : 8;
        channel.sweep_enabled = period != 0 || shift != 0;
        if (shift != 0 && CalculateSweep(channel) > 2047)
        {
            channel.enabled = false;
        }
    }
}

void APU::TriggerWave() noexcept
{
    wave_.enabled = wave_.dac_enabled;
    if (wave_.length_counter == 0)
    {
        wave_.length_counter = 256 - wave_.length_load;
    }
    wave_.timer = (2048 - wave_.frequency) * 2;
    wave_.position = 0;
}

void APU::TriggerNoise() noexcept
{
    noise_.enabled = noise_.dac_enabled;
    if (noise_.length_counter == 0)
    {
        const unsigned load = noise_.length_load & 0x3F;
        noise_.length_counter = 64 - load;
    }
    noise_.timer = NoisePeriod();
    noise_.lfsr = 0x7FFF;
    noise_.volume = (noise_.envelope >> 4) & 0x0F;
    noise_.envelope_timer = noise_.envelope & 0x07;
}

unsigned APU::CalculateSweep(const PulseChannel &channel) const noexcept
{
    const unsigned shift = channel.sweep & 0x07;
    const unsigned delta = channel.sweep_shadow >> shift;
    if ((channel.sweep & 0x08) != 0)
    {
        return channel.sweep_shadow - delta;
    }
    return channel.sweep_shadow + delta;
}

unsigned APU::NoisePeriod() const noexcept
{
    const unsigned divisor = 8u << (noise_.polynomial & 0x07);
    const unsigned shift = (noise_.polynomial >> 4) & 0x0F;
    return divisor << shift;
}

unsigned APU::WaveNibble(unsigned position) const noexcept
{
    const Byte value = wave_ram_[(position >> 1) & 0x0F];
    if ((position & 1u) == 0)
    {
        return (value >> 4) & 0x0F;
    }
    return value & 0x0F;
}

int APU::PulseOutput(const PulseChannel &channel) const noexcept
{
    if (!channel.enabled || !channel.dac_enabled)
    {
        return 0;
    }
    const unsigned duty = (channel.duty_length >> 6) & 0x03;
    const bool high = kDutyTable[duty][channel.duty_position & 0x07] != 0;
    const int digital = high ? static_cast<int>(channel.volume) : 0;
    return 2 * digital - 15;
}

int APU::WaveOutput() const noexcept
{
    if (!wave_.enabled || !wave_.dac_enabled)
    {
        return 0;
    }
    const unsigned volume_code = (wave_.volume >> 5) & 0x03;
    if (volume_code == 0)
    {
        return 0;
    }
    unsigned digital = wave_.sample_buffer & 0x0F;
    if (volume_code == 2)
    {
        digital >>= 1;
    }
    else if (volume_code == 3)
    {
        digital >>= 2;
    }
    return 2 * static_cast<int>(digital) - 15;
}

int APU::NoiseOutput() const noexcept
{
    if (!noise_.enabled || !noise_.dac_enabled)
    {
        return 0;
    }
    const bool high = (noise_.lfsr & 1u) == 0;
    const int digital = high ? static_cast<int>(noise_.volume) : 0;
    return 2 * digital - 15;
}

StereoSample APU::Mix() const noexcept
{
    if (!powered_)
    {
        return {};
    }
    const int outputs[4] = {
        PulseOutput(pulse1_),
        PulseOutput(pulse2_),
        WaveOutput(),
        NoiseOutput(),
    };

    int left_sum = 0;
    int right_sum = 0;
    for (unsigned channel = 0; channel < 4; ++channel)
    {
        if ((static_cast<unsigned>(nr51_) & (1u << (4 + channel))) != 0)
        {
            left_sum += outputs[channel];
        }
        if ((static_cast<unsigned>(nr51_) & (1u << channel)) != 0)
        {
            right_sum += outputs[channel];
        }
    }

    const int left_volume = static_cast<int>((nr50_ >> 4) & 0x07) + 1;
    const int right_volume = static_cast<int>(nr50_ & 0x07) + 1;
    constexpr int kSampleScale = 64;
    const auto clamp = [](int value) noexcept -> std::int16_t {
        if (value > 32767)
        {
            return 32767;
        }
        if (value < -32768)
        {
            return -32768;
        }
        return static_cast<std::int16_t>(value);
    };
    return StereoSample{
        clamp(left_sum * left_volume * kSampleScale),
        clamp(right_sum * right_volume * kSampleScale),
    };
}

void APU::EmitSample() noexcept
{
    if (!recording_)
    {
        return;
    }
    samples_.push_back(powered_ ? Mix() : StereoSample{});
}

ApuState APU::CaptureState() const noexcept
{
    ApuState state;
    state.sample_accumulator = sample_accumulator_;
    state.frame_timer = frame_timer_;
    state.frame_step = frame_step_;
    state.powered = powered_;
    state.recording = recording_;
    state.nr50 = nr50_;
    state.nr51 = nr51_;
    state.wave_ram = wave_ram_;

    const auto capturePulse = [](const PulseChannel &pulse) noexcept {
        ApuPulseState out;
        out.sweep = pulse.sweep;
        out.duty_length = pulse.duty_length;
        out.envelope = pulse.envelope;
        out.frequency_low = pulse.frequency_low;
        out.control = pulse.control;
        out.length_counter = pulse.length_counter;
        out.frequency = pulse.frequency;
        out.timer = pulse.timer;
        out.duty_position = pulse.duty_position;
        out.volume = pulse.volume;
        out.envelope_timer = pulse.envelope_timer;
        out.sweep_timer = pulse.sweep_timer;
        out.sweep_shadow = pulse.sweep_shadow;
        out.length_enable = pulse.length_enable;
        out.enabled = pulse.enabled;
        out.dac_enabled = pulse.dac_enabled;
        out.sweep_enabled = pulse.sweep_enabled;
        return out;
    };

    state.pulse1 = capturePulse(pulse1_);
    state.pulse2 = capturePulse(pulse2_);

    state.wave.dac = wave_.dac;
    state.wave.length_load = wave_.length_load;
    state.wave.volume = wave_.volume;
    state.wave.frequency_low = wave_.frequency_low;
    state.wave.control = wave_.control;
    state.wave.length_counter = wave_.length_counter;
    state.wave.frequency = wave_.frequency;
    state.wave.timer = wave_.timer;
    state.wave.position = wave_.position;
    state.wave.sample_buffer = wave_.sample_buffer;
    state.wave.length_enable = wave_.length_enable;
    state.wave.enabled = wave_.enabled;
    state.wave.dac_enabled = wave_.dac_enabled;

    state.noise.length_load = noise_.length_load;
    state.noise.envelope = noise_.envelope;
    state.noise.polynomial = noise_.polynomial;
    state.noise.control = noise_.control;
    state.noise.length_counter = noise_.length_counter;
    state.noise.timer = noise_.timer;
    state.noise.volume = noise_.volume;
    state.noise.envelope_timer = noise_.envelope_timer;
    state.noise.lfsr = noise_.lfsr;
    state.noise.length_enable = noise_.length_enable;
    state.noise.enabled = noise_.enabled;
    state.noise.dac_enabled = noise_.dac_enabled;

    return state;
}

void APU::RestoreState(const ApuState &state) noexcept
{
    sample_accumulator_ = state.sample_accumulator;
    frame_timer_ = state.frame_timer;
    frame_step_ = state.frame_step;
    powered_ = state.powered;
    recording_ = state.recording;
    nr50_ = state.nr50;
    nr51_ = state.nr51;
    wave_ram_ = state.wave_ram;

    const auto restorePulse = [](PulseChannel &pulse, const ApuPulseState &in) noexcept {
        pulse.sweep = in.sweep;
        pulse.duty_length = in.duty_length;
        pulse.envelope = in.envelope;
        pulse.frequency_low = in.frequency_low;
        pulse.control = in.control;
        pulse.length_counter = in.length_counter;
        pulse.frequency = in.frequency;
        pulse.timer = in.timer;
        pulse.duty_position = in.duty_position;
        pulse.volume = in.volume;
        pulse.envelope_timer = in.envelope_timer;
        pulse.sweep_timer = in.sweep_timer;
        pulse.sweep_shadow = in.sweep_shadow;
        pulse.length_enable = in.length_enable;
        pulse.enabled = in.enabled;
        pulse.dac_enabled = in.dac_enabled;
        pulse.sweep_enabled = in.sweep_enabled;
    };

    restorePulse(pulse1_, state.pulse1);
    restorePulse(pulse2_, state.pulse2);

    wave_.dac = state.wave.dac;
    wave_.length_load = state.wave.length_load;
    wave_.volume = state.wave.volume;
    wave_.frequency_low = state.wave.frequency_low;
    wave_.control = state.wave.control;
    wave_.length_counter = state.wave.length_counter;
    wave_.frequency = state.wave.frequency;
    wave_.timer = state.wave.timer;
    wave_.position = state.wave.position;
    wave_.sample_buffer = state.wave.sample_buffer;
    wave_.length_enable = state.wave.length_enable;
    wave_.enabled = state.wave.enabled;
    wave_.dac_enabled = state.wave.dac_enabled;

    noise_.length_load = state.noise.length_load;
    noise_.envelope = state.noise.envelope;
    noise_.polynomial = state.noise.polynomial;
    noise_.control = state.noise.control;
    noise_.length_counter = state.noise.length_counter;
    noise_.timer = state.noise.timer;
    noise_.volume = state.noise.volume;
    noise_.envelope_timer = state.noise.envelope_timer;
    noise_.lfsr = state.noise.lfsr;
    noise_.length_enable = state.noise.length_enable;
    noise_.enabled = state.noise.enabled;
    noise_.dac_enabled = state.noise.dac_enabled;
}
