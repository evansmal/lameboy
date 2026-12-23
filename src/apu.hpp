#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

#include "state.hpp"
#include "types.hpp"

struct StereoSample
{
    std::int16_t left = 0;
    std::int16_t right = 0;
};

class APU
{
public:
    static constexpr std::uint32_t kClockRate = 4194304;
    static constexpr std::uint32_t kDefaultSampleRate = 44100;

    explicit APU(std::uint32_t sample_rate = kDefaultSampleRate) noexcept;

    void Reset() noexcept;
    // DMG post-boot register state (NR11/NR12/NR50/NR51 defaults and NR52
    // powered on with channel 1 flagged active).
    void ResetPostBoot() noexcept;
    void Tick(unsigned cycles) noexcept;

    // Memory-mapped registers FF10-FF3F (NR10-NR52 and wave RAM).
    [[nodiscard]] Byte Read(Word address) const noexcept;
    void Write(Word address, Byte value) noexcept;

    [[nodiscard]] std::uint32_t SampleRate() const noexcept { return sample_rate_; }

    // Sample capture. Recording is enabled by default; disabling it avoids
    // buffering samples when audio output is not requested.
    void SetRecording(bool enabled) noexcept { recording_ = enabled; }
    [[nodiscard]] bool Recording() const noexcept { return recording_; }
    void ClearSamples() noexcept { samples_.clear(); }
    [[nodiscard]] const std::vector<StereoSample> &Samples() const noexcept { return samples_; }
    [[nodiscard]] std::vector<StereoSample> DrainSamples() noexcept;

    // Write captured samples as a 16-bit stereo PCM WAV file.
    [[nodiscard]] bool SaveWav(const std::filesystem::path &path) const noexcept;
    [[nodiscard]] static bool WriteWav(const std::filesystem::path &path,
                                       std::span<const StereoSample> samples,
                                       std::uint32_t sample_rate = kDefaultSampleRate) noexcept;

    // Save-state support.
    [[nodiscard]] ApuState CaptureState() const noexcept;
    void RestoreState(const ApuState &state) noexcept;

private:
    struct PulseChannel
    {
        Byte sweep = 0;         // NR10 (channel 1 only)
        Byte duty_length = 0;   // NRx1
        Byte envelope = 0;      // NRx2
        Byte frequency_low = 0; // NRx3
        Byte control = 0;       // NRx4: length enable + frequency high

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

    struct WaveChannel
    {
        Byte dac = 0;          // NR30 bit 7
        Byte length_load = 0;  // NR31
        Byte volume = 0;       // NR32 bits 6-5
        Byte frequency_low = 0;
        Byte control = 0;      // NR34: length enable + frequency high

        unsigned length_counter = 0;
        unsigned frequency = 0;
        unsigned timer = 0;
        unsigned position = 0;
        unsigned sample_buffer = 0;
        bool length_enable = false;
        bool enabled = false;
        bool dac_enabled = false;
    };

    struct NoiseChannel
    {
        Byte length_load = 0; // NR41 bits 5-0
        Byte envelope = 0;    // NR42
        Byte polynomial = 0;  // NR43
        Byte control = 0;     // NR44: length enable

        unsigned length_counter = 0;
        unsigned timer = 0;
        unsigned volume = 0;
        unsigned envelope_timer = 0;
        Word lfsr = 0x7FFF;
        bool length_enable = false;
        bool enabled = false;
        bool dac_enabled = false;
    };

    static constexpr unsigned kFrameSequencerPeriod = 8192;

    void PowerOff() noexcept;

    void ClockFrameSequencer() noexcept;
    void ClockLength() noexcept;
    void ClockEnvelopes() noexcept;
    void ClockSweep() noexcept;

    void TickPulseTimer(PulseChannel &channel) noexcept;
    void TickWaveTimer() noexcept;
    void TickNoiseTimer() noexcept;

    void TriggerPulse(PulseChannel &channel, bool has_sweep) noexcept;
    void TriggerWave() noexcept;
    void TriggerNoise() noexcept;

    [[nodiscard]] unsigned CalculateSweep(const PulseChannel &channel) const noexcept;
    [[nodiscard]] unsigned NoisePeriod() const noexcept;
    [[nodiscard]] unsigned WaveNibble(unsigned position) const noexcept;

    [[nodiscard]] int PulseOutput(const PulseChannel &channel) const noexcept;
    [[nodiscard]] int WaveOutput() const noexcept;
    [[nodiscard]] int NoiseOutput() const noexcept;
    [[nodiscard]] StereoSample Mix() const noexcept;
    void EmitSample() noexcept;

    std::uint32_t sample_rate_ = kDefaultSampleRate;
    std::uint64_t sample_accumulator_ = 0;
    unsigned frame_timer_ = 0;
    unsigned frame_step_ = 0;
    bool powered_ = false;
    bool recording_ = true;

    Byte nr50_ = 0;
    Byte nr51_ = 0;
    std::array<Byte, 16> wave_ram_{};
    PulseChannel pulse1_{};
    PulseChannel pulse2_{};
    WaveChannel wave_{};
    NoiseChannel noise_{};
    std::vector<StereoSample> samples_;
};
