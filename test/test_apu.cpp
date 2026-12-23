#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "apu.hpp"
#include "bus.hpp"
#include "cartridge.hpp"
#include "system.hpp"

#define ASSERT(condition)                                                             \
    do                                                                                \
    {                                                                                 \
        if (!(condition))                                                             \
        {                                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                             \
        }                                                                             \
    } while (false)

namespace
{

void PowerOn(APU &apu)
{
    apu.Write(0xFF26, 0x80);
}

int LeftAmplitude(const std::vector<StereoSample> &samples, std::size_t begin, std::size_t end)
{
    ASSERT(begin < end);
    ASSERT(end <= samples.size());
    int minimum = samples[begin].left;
    int maximum = samples[begin].left;
    for (std::size_t i = begin; i < end; ++i)
    {
        minimum = std::min(minimum, static_cast<int>(samples[i].left));
        maximum = std::max(maximum, static_cast<int>(samples[i].left));
    }
    return maximum - minimum;
}

std::vector<Byte> ReadFile(const std::filesystem::path &path)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    ASSERT(in.good());
    const std::streamsize size = in.tellg();
    ASSERT(size >= 0);
    in.seekg(0);
    std::vector<Byte> data(static_cast<std::size_t>(size));
    if (size > 0)
    {
        in.read(reinterpret_cast<char *>(data.data()), size);
        ASSERT(in.good());
    }
    return data;
}

bool TagEquals(const std::vector<Byte> &data, std::size_t offset, std::string_view tag)
{
    if (offset + tag.size() > data.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < tag.size(); ++i)
    {
        if (data[offset + i] != static_cast<Byte>(tag[i]))
        {
            return false;
        }
    }
    return true;
}

std::uint32_t Le16(const std::vector<Byte> &data, std::size_t offset)
{
    ASSERT(offset + 2 <= data.size());
    return static_cast<std::uint32_t>(data[offset]) |
           (static_cast<std::uint32_t>(data[offset + 1]) << 8);
}

std::uint32_t Le32(const std::vector<Byte> &data, std::size_t offset)
{
    ASSERT(offset + 4 <= data.size());
    return static_cast<std::uint32_t>(data[offset]) |
           (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(data[offset + 3]) << 24);
}

void CheckWavHeader(const std::vector<Byte> &data, std::uint32_t expected_data_size,
                    std::uint32_t expected_sample_rate = 44100)
{
    ASSERT(data.size() >= 44);
    ASSERT(TagEquals(data, 0, "RIFF"));
    ASSERT(Le32(data, 4) == 36 + expected_data_size);
    ASSERT(TagEquals(data, 8, "WAVE"));
    ASSERT(TagEquals(data, 12, "fmt "));
    ASSERT(Le32(data, 16) == 16);
    ASSERT(Le16(data, 20) == 1); // PCM
    ASSERT(Le16(data, 22) == 2); // stereo
    ASSERT(Le32(data, 24) == expected_sample_rate);
    ASSERT(Le32(data, 28) == expected_sample_rate * 4);
    ASSERT(Le16(data, 32) == 4);
    ASSERT(Le16(data, 34) == 16);
    ASSERT(TagEquals(data, 36, "data"));
    ASSERT(Le32(data, 40) == expected_data_size);
    ASSERT(data.size() == 44 + expected_data_size);
}

void TestRegistersAndPower()
{
    APU apu;

    ASSERT(apu.Read(0xFF10) == 0x80);
    ASSERT(apu.Read(0xFF11) == 0x3F);
    ASSERT(apu.Read(0xFF12) == 0x00);
    ASSERT(apu.Read(0xFF13) == 0xFF);
    ASSERT(apu.Read(0xFF14) == 0xBF);
    ASSERT(apu.Read(0xFF15) == 0xFF);
    ASSERT(apu.Read(0xFF16) == 0x3F);
    ASSERT(apu.Read(0xFF17) == 0x00);
    ASSERT(apu.Read(0xFF18) == 0xFF);
    ASSERT(apu.Read(0xFF19) == 0xBF);
    ASSERT(apu.Read(0xFF1A) == 0x7F);
    ASSERT(apu.Read(0xFF1B) == 0xFF);
    ASSERT(apu.Read(0xFF1C) == 0x9F);
    ASSERT(apu.Read(0xFF1D) == 0xFF);
    ASSERT(apu.Read(0xFF1E) == 0xBF);
    ASSERT(apu.Read(0xFF1F) == 0xFF);
    ASSERT(apu.Read(0xFF20) == 0xFF);
    ASSERT(apu.Read(0xFF21) == 0x00);
    ASSERT(apu.Read(0xFF22) == 0x00);
    ASSERT(apu.Read(0xFF23) == 0xBF);
    ASSERT(apu.Read(0xFF24) == 0x00);
    ASSERT(apu.Read(0xFF25) == 0x00);
    ASSERT(apu.Read(0xFF26) == 0x70);
    ASSERT(apu.Read(0xFF27) == 0xFF);
    ASSERT(apu.Read(0xFF2F) == 0xFF);
    for (Word address = 0xFF30; address <= 0xFF3F; ++address)
    {
        ASSERT(apu.Read(address) == 0x00);
    }

    // Writes are ignored while powered off.
    apu.Write(0xFF10, 0xFF);
    apu.Write(0xFF12, 0xFF);
    apu.Write(0xFF24, 0xFF);
    apu.Write(0xFF30, 0xAA);
    ASSERT(apu.Read(0xFF10) == 0x80);
    ASSERT(apu.Read(0xFF12) == 0x00);
    ASSERT(apu.Read(0xFF24) == 0x00);
    ASSERT(apu.Read(0xFF30) == 0x00);
    ASSERT(apu.Read(0xFF26) == 0x70);

    PowerOn(apu);
    ASSERT(apu.Read(0xFF26) == 0xF0);

    apu.Write(0xFF10, 0xFF);
    ASSERT(apu.Read(0xFF10) == 0xFF);
    apu.Write(0xFF11, 0xFF);
    ASSERT(apu.Read(0xFF11) == 0xFF);
    apu.Write(0xFF11, 0x00);
    ASSERT(apu.Read(0xFF11) == 0x3F);
    apu.Write(0xFF12, 0xAB);
    ASSERT(apu.Read(0xFF12) == 0xAB);
    apu.Write(0xFF13, 0x34);
    ASSERT(apu.Read(0xFF13) == 0xFF);
    apu.Write(0xFF14, 0x40);
    ASSERT(apu.Read(0xFF14) == 0xFF);
    apu.Write(0xFF14, 0x00);
    ASSERT(apu.Read(0xFF14) == 0xBF);

    apu.Write(0xFF16, 0xFF);
    ASSERT(apu.Read(0xFF16) == 0xFF);
    apu.Write(0xFF16, 0x00);
    ASSERT(apu.Read(0xFF16) == 0x3F);
    apu.Write(0xFF17, 0x34);
    ASSERT(apu.Read(0xFF17) == 0x34);
    apu.Write(0xFF18, 0x99);
    ASSERT(apu.Read(0xFF18) == 0xFF);
    apu.Write(0xFF19, 0x47);
    ASSERT(apu.Read(0xFF19) == 0xFF);
    apu.Write(0xFF19, 0x07);
    ASSERT(apu.Read(0xFF19) == 0xBF);

    apu.Write(0xFF1A, 0xFF);
    ASSERT(apu.Read(0xFF1A) == 0xFF);
    apu.Write(0xFF1A, 0x00);
    ASSERT(apu.Read(0xFF1A) == 0x7F);
    apu.Write(0xFF1B, 0x12);
    ASSERT(apu.Read(0xFF1B) == 0xFF);
    apu.Write(0xFF1C, 0x60);
    ASSERT(apu.Read(0xFF1C) == 0xFF);
    apu.Write(0xFF1C, 0x20);
    ASSERT(apu.Read(0xFF1C) == 0xBF);
    apu.Write(0xFF1C, 0x00);
    ASSERT(apu.Read(0xFF1C) == 0x9F);
    apu.Write(0xFF1D, 0x12);
    ASSERT(apu.Read(0xFF1D) == 0xFF);
    apu.Write(0xFF1E, 0x47);
    ASSERT(apu.Read(0xFF1E) == 0xFF);
    apu.Write(0xFF1E, 0x07);
    ASSERT(apu.Read(0xFF1E) == 0xBF);

    apu.Write(0xFF20, 0xFF);
    ASSERT(apu.Read(0xFF20) == 0xFF);
    apu.Write(0xFF21, 0xAB);
    ASSERT(apu.Read(0xFF21) == 0xAB);
    apu.Write(0xFF22, 0x5A);
    ASSERT(apu.Read(0xFF22) == 0x5A);
    apu.Write(0xFF23, 0x40);
    ASSERT(apu.Read(0xFF23) == 0xFF);
    apu.Write(0xFF23, 0x00);
    ASSERT(apu.Read(0xFF23) == 0xBF);

    apu.Write(0xFF24, 0xA5);
    ASSERT(apu.Read(0xFF24) == 0xA5);
    apu.Write(0xFF25, 0x3C);
    ASSERT(apu.Read(0xFF25) == 0x3C);

    for (Word i = 0; i < 16; ++i)
    {
        apu.Write(static_cast<Word>(0xFF30 + i), static_cast<Byte>((i * 17u + 3u) & 0xFFu));
    }
    for (Word i = 0; i < 16; ++i)
    {
        ASSERT(apu.Read(static_cast<Word>(0xFF30 + i)) ==
               static_cast<Byte>((i * 17u + 3u) & 0xFFu));
    }

    // Powering off clears channel registers, master controls and wave RAM.
    apu.Write(0xFF26, 0x00);
    ASSERT(apu.Read(0xFF26) == 0x70);
    ASSERT(apu.Read(0xFF10) == 0x80);
    ASSERT(apu.Read(0xFF11) == 0x3F);
    ASSERT(apu.Read(0xFF12) == 0x00);
    ASSERT(apu.Read(0xFF22) == 0x00);
    ASSERT(apu.Read(0xFF24) == 0x00);
    ASSERT(apu.Read(0xFF25) == 0x00);
    for (Word address = 0xFF30; address <= 0xFF3F; ++address)
    {
        ASSERT(apu.Read(address) == 0x00);
    }

    // Powering back on re-enables register writes but keeps registers clear.
    PowerOn(apu);
    ASSERT(apu.Read(0xFF26) == 0xF0);
    ASSERT(apu.Read(0xFF12) == 0x00);
    ASSERT(apu.Read(0xFF24) == 0x00);
    apu.Write(0xFF24, 0x77);
    ASSERT(apu.Read(0xFF24) == 0x77);
}

void TestLengthCounter()
{
    {
        APU apu;
        PowerOn(apu);
        // Length load 63 -> counter 1; duty 50%.
        apu.Write(0xFF11, 0x80 | 0x3F);
        apu.Write(0xFF12, 0xF0);
        apu.Write(0xFF13, 0xFF);
        apu.Write(0xFF14, 0xC7); // trigger + length enable + high freq bits.
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(8191);
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(1);
        ASSERT((apu.Read(0xFF26) & 0x01) == 0);
    }

    {
        APU apu;
        PowerOn(apu);
        // Length load 62 -> counter 2; length clocks at steps 0, 2, 4, 6.
        apu.Write(0xFF11, 0x80 | 0x3E);
        apu.Write(0xFF12, 0xF0);
        apu.Write(0xFF13, 0xFF);
        apu.Write(0xFF14, 0xC7);
        apu.Tick(8192);
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(8192); // step 1 does not clock length.
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(8192); // step 2 clocks length 1 -> 0.
        ASSERT((apu.Read(0xFF26) & 0x01) == 0);
    }

    {
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF11, 0x80 | 0x3F);
        apu.Write(0xFF12, 0xF0);
        apu.Write(0xFF13, 0xFF);
        apu.Write(0xFF14, 0xC7);
        apu.Tick(8192);
        ASSERT((apu.Read(0xFF26) & 0x01) == 0);

        // Retrigger reloads the expired length counter (frame step is now 1).
        apu.Write(0xFF14, 0xC7);
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(8192); // step 1: no length clock.
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(8192); // step 2: length clock disables again.
        ASSERT((apu.Read(0xFF26) & 0x01) == 0);
    }

    {
        // Wave length load 255 -> counter 1.
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF1A, 0x80);
        apu.Write(0xFF1B, 0xFF);
        apu.Write(0xFF1C, 0x20);
        apu.Write(0xFF1E, 0xC0); // trigger + length enable, frequency 0.
        ASSERT((apu.Read(0xFF26) & 0x04) != 0);
        apu.Tick(8192);
        ASSERT((apu.Read(0xFF26) & 0x04) == 0);
    }
}

void TestEnvelope()
{
    {
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF24, 0x77);
        apu.Write(0xFF25, 0x11);
        apu.Write(0xFF11, 0x80); // 50% duty.
        apu.Write(0xFF12, 0xF1); // initial volume 15, decrease, period 1.
        apu.Write(0xFF13, 0x00);
        apu.Write(0xFF14, 0x86); // trigger, frequency 0x600.

        apu.Tick(65536);
        const std::size_t end0 = apu.Samples().size();
        apu.Tick(65536);
        const std::size_t end1 = apu.Samples().size();
        apu.Tick(65536);
        const std::size_t end2 = apu.Samples().size();
        ASSERT(end0 > 0 && end1 > end0 && end2 > end1);

        const int amp0 = LeftAmplitude(apu.Samples(), 0, end0);
        const int amp1 = LeftAmplitude(apu.Samples(), end0, end1);
        const int amp2 = LeftAmplitude(apu.Samples(), end1, end2);
        ASSERT(amp0 > amp1);
        ASSERT(amp1 > amp2);
        ASSERT(amp2 > 0);
    }

    {
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF24, 0x77);
        apu.Write(0xFF25, 0x11);
        apu.Write(0xFF11, 0x80);
        apu.Write(0xFF12, 0x49); // initial volume 4, increase, period 1.
        apu.Write(0xFF13, 0x00);
        apu.Write(0xFF14, 0x86);

        apu.Tick(65536);
        const std::size_t end0 = apu.Samples().size();
        apu.Tick(65536);
        const std::size_t end1 = apu.Samples().size();
        apu.Tick(65536);
        const std::size_t end2 = apu.Samples().size();
        ASSERT(end0 > 0 && end1 > end0 && end2 > end1);

        const int amp0 = LeftAmplitude(apu.Samples(), 0, end0);
        const int amp1 = LeftAmplitude(apu.Samples(), end0, end1);
        const int amp2 = LeftAmplitude(apu.Samples(), end1, end2);
        ASSERT(amp2 > amp1);
        ASSERT(amp1 > amp0);
        ASSERT(amp0 > 0);
    }
}

void TestSweep()
{
    {
        // Immediate overflow on trigger disables channel 1.
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF10, 0x12); // period 1, add, shift 2.
        apu.Write(0xFF11, 0x80);
        apu.Write(0xFF12, 0xF0);
        apu.Write(0xFF13, 0x00);
        apu.Write(0xFF14, 0x87); // trigger, frequency 0x700.
        ASSERT((apu.Read(0xFF26) & 0x01) == 0);
    }

    {
        // Sweep period 1 ticks at 128 Hz (frame sequencer steps 2 and 6);
        // 0x500 + 0x280 = 0x780, and the follow-up check overflows.
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF10, 0x11); // period 1, add, shift 1.
        apu.Write(0xFF11, 0x80);
        apu.Write(0xFF12, 0xF0);
        apu.Write(0xFF13, 0x00);
        apu.Write(0xFF14, 0x85); // trigger, frequency 0x500.
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(24575);
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(1);
        ASSERT((apu.Read(0xFF26) & 0x01) == 0);
    }

    {
        // A non-overflowing sweep keeps the channel enabled after a clock.
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF10, 0x11); // period 1, add, shift 1.
        apu.Write(0xFF11, 0x80);
        apu.Write(0xFF12, 0xF0);
        apu.Write(0xFF13, 0x00);
        apu.Write(0xFF14, 0x81); // trigger, frequency 0x100.
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
        apu.Tick(24576); // 0x100 -> 0x180, follow-up check 0x240 <= 0x7FF.
        ASSERT((apu.Read(0xFF26) & 0x01) != 0);
    }
}

void TestWaveChannel()
{
    APU apu;
    PowerOn(apu);
    constexpr std::array<Byte, 16> kWave{
        0xF0, 0x0F, 0xAA, 0x55, 0xFF, 0x00, 0xCC, 0x33,
        0xE1, 0x1E, 0x87, 0x78, 0x96, 0x69, 0xB4, 0x4B,
    };
    for (Word i = 0; i < kWave.size(); ++i)
    {
        apu.Write(static_cast<Word>(0xFF30 + i), kWave[i]);
        ASSERT(apu.Read(static_cast<Word>(0xFF30 + i)) == kWave[i]);
    }

    apu.Write(0xFF24, 0x77);
    apu.Write(0xFF25, 0x44); // channel 3 on both sides.
    apu.Write(0xFF1A, 0x80); // DAC on.
    apu.Write(0xFF1B, 0x00);
    apu.Write(0xFF1C, 0x20); // 100% volume.
    apu.Write(0xFF1D, 0x00);
    apu.Write(0xFF1E, 0x87); // trigger, frequency 0x700 (2 T-cycles per period unit).
    ASSERT((apu.Read(0xFF26) & 0x04) != 0);
    ASSERT(apu.Read(0xFF30) == kWave[0]);

    apu.ClearSamples();
    apu.Tick(40000);
    ASSERT(apu.Samples().size() > 100);
    const int amplitude = LeftAmplitude(apu.Samples(), 0, apu.Samples().size());
    ASSERT(amplitude > 0);

    // Muted wave output contributes zero.
    apu.Write(0xFF1C, 0x00);
    apu.ClearSamples();
    apu.Tick(2000);
    for (const StereoSample &sample : apu.Samples())
    {
        ASSERT(sample.left == 0);
        ASSERT(sample.right == 0);
    }

    // Turning the DAC off disables channel 3; triggering with DAC off fails.
    apu.Write(0xFF1C, 0x20);
    apu.Write(0xFF1A, 0x00);
    ASSERT((apu.Read(0xFF26) & 0x04) == 0);
    apu.Write(0xFF1E, 0x87);
    ASSERT((apu.Read(0xFF26) & 0x04) == 0);
}

void TestNoiseChannel()
{
    {
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF24, 0x77);
        apu.Write(0xFF25, 0x88); // channel 4 on both sides.
        apu.Write(0xFF21, 0xF0);
        apu.Write(0xFF22, 0x00); // 15-bit, divisor 0, shift 0: period 8 cycles.
        apu.Write(0xFF23, 0x80);
        ASSERT((apu.Read(0xFF26) & 0x08) != 0);
        apu.ClearSamples();
        apu.Tick(8000);
        ASSERT(!apu.Samples().empty());
        const int amplitude = LeftAmplitude(apu.Samples(), 0, apu.Samples().size());
        ASSERT(amplitude > 0);
    }

    {
        APU apu;
        PowerOn(apu);
        apu.Write(0xFF24, 0x77);
        apu.Write(0xFF25, 0x88);
        apu.Write(0xFF21, 0xF0);
        apu.Write(0xFF22, 0x08); // 7-bit width mode.
        apu.Write(0xFF23, 0x80);
        ASSERT((apu.Read(0xFF26) & 0x08) != 0);
        apu.ClearSamples();
        apu.Tick(8000);
        ASSERT(!apu.Samples().empty());
        const int amplitude = LeftAmplitude(apu.Samples(), 0, apu.Samples().size());
        ASSERT(amplitude > 0);
    }
}

void TestMixer()
{
    APU apu;
    PowerOn(apu);
    apu.Write(0xFF11, 0x80); // 50% duty, position 0 high.
    apu.Write(0xFF12, 0xF0); // volume 15, DAC on.
    apu.Write(0xFF13, 0x00);
    apu.Write(0xFF14, 0x80); // trigger, frequency 0 (long duty step).
    apu.Write(0xFF24, 0x77); // left and right master volume 8.
    apu.Write(0xFF25, 0x10); // channel 1 left only.

    apu.Tick(1000);
    ASSERT(!apu.Samples().empty());
    const int left_amplitude = apu.Samples().front().left;
    ASSERT(left_amplitude > 0);
    for (const StereoSample &sample : apu.Samples())
    {
        ASSERT(sample.left == left_amplitude);
        ASSERT(sample.right == 0);
    }

    // Master volume 0 is 1/8 of master volume 7.
    apu.Write(0xFF24, 0x00);
    apu.ClearSamples();
    apu.Tick(1000);
    ASSERT(!apu.Samples().empty());
    const int quiet_amplitude = apu.Samples().front().left;
    ASSERT(quiet_amplitude > 0);
    ASSERT(left_amplitude == quiet_amplitude * 8);
    for (const StereoSample &sample : apu.Samples())
    {
        ASSERT(sample.left == quiet_amplitude);
        ASSERT(sample.right == 0);
    }

    // Panning to the right only.
    apu.Write(0xFF24, 0x77);
    apu.Write(0xFF25, 0x01);
    apu.ClearSamples();
    apu.Tick(1000);
    ASSERT(!apu.Samples().empty());
    for (const StereoSample &sample : apu.Samples())
    {
        ASSERT(sample.left == 0);
        ASSERT(sample.right == left_amplitude);
    }

    // Panning off mutes the channel.
    apu.Write(0xFF25, 0x00);
    apu.ClearSamples();
    apu.Tick(1000);
    ASSERT(!apu.Samples().empty());
    for (const StereoSample &sample : apu.Samples())
    {
        ASSERT(sample.left == 0);
        ASSERT(sample.right == 0);
    }

    // Disabling the DAC disables the channel and produces silence.
    apu.Write(0xFF25, 0x11);
    apu.Write(0xFF12, 0x00);
    ASSERT((apu.Read(0xFF26) & 0x01) == 0);
    apu.ClearSamples();
    apu.Tick(1000);
    for (const StereoSample &sample : apu.Samples())
    {
        ASSERT(sample.left == 0);
        ASSERT(sample.right == 0);
    }
}

void TestWavWriter()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "lameboy_apu_test.wav";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    const std::vector<StereoSample> samples{
        {0, 0},
        {1, -1},
        {1234, -2345},
        {-32768, 32767},
    };
    ASSERT(APU::WriteWav(path, samples, 44100));
    const std::vector<Byte> data = ReadFile(path);
    CheckWavHeader(data, static_cast<std::uint32_t>(samples.size() * 4));
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const auto left = static_cast<std::uint16_t>(samples[i].left);
        const auto right = static_cast<std::uint16_t>(samples[i].right);
        const std::size_t offset = 44 + i * 4;
        ASSERT(data[offset] == static_cast<Byte>(left & 0xFFu));
        ASSERT(data[offset + 1] == static_cast<Byte>((left >> 8) & 0xFFu));
        ASSERT(data[offset + 2] == static_cast<Byte>(right & 0xFFu));
        ASSERT(data[offset + 3] == static_cast<Byte>((right >> 8) & 0xFFu));
    }

    // Empty capture still writes a valid WAV file.
    ASSERT(APU::WriteWav(path, std::span<const StereoSample>{}, 44100));
    const std::vector<Byte> empty_data = ReadFile(path);
    CheckWavHeader(empty_data, 0);

    // SaveWav uses the APU's captured samples and configured sample rate.
    APU apu(44100);
    PowerOn(apu);
    apu.Write(0xFF24, 0x77);
    apu.Write(0xFF25, 0x11);
    apu.Write(0xFF11, 0x80);
    apu.Write(0xFF12, 0xF0);
    apu.Write(0xFF14, 0x80);
    apu.Tick(4000);
    ASSERT(!apu.Samples().empty());
    const std::size_t sample_count = apu.Samples().size();
    ASSERT(apu.SaveWav(path));
    const std::vector<Byte> saved = ReadFile(path);
    CheckWavHeader(saved, static_cast<std::uint32_t>(sample_count * 4));
    ASSERT(std::filesystem::file_size(path) == 44 + sample_count * 4);

    // DrainSamples empties the buffer; recording can be disabled.
    const std::vector<StereoSample> drained = apu.DrainSamples();
    ASSERT(drained.size() == sample_count);
    ASSERT(apu.Samples().empty());
    apu.SetRecording(false);
    apu.Tick(4000);
    ASSERT(apu.Samples().empty());
    apu.SetRecording(true);
    apu.Tick(1000);
    ASSERT(!apu.Samples().empty());

    // Fractional accumulator matches the exact 4194304 Hz -> 44100 Hz ratio.
    APU timing(44100);
    timing.Tick(60u * 70224u);
    const std::size_t frame_samples =
        static_cast<std::size_t>((60ull * 70224ull * 44100ull) / APU::kClockRate);
    ASSERT(timing.Samples().size() == frame_samples);

    // Configurable sample rate with fractional accumulator.
    APU custom(48000);
    ASSERT(custom.SampleRate() == 48000);
    custom.SetRecording(true);
    custom.Tick(96000);
    const std::size_t expected =
        static_cast<std::size_t>((96000ull * 48000ull) / APU::kClockRate);
    ASSERT(custom.Samples().size() == expected);
    custom.ClearSamples();
    ASSERT(custom.SaveWav(path));
    const std::vector<Byte> custom_data = ReadFile(path);
    CheckWavHeader(custom_data, 0, 48000);

    std::filesystem::remove(path, ignored);
}

void TestBusIntegration()
{
    auto cartridge = Cartridge::Load("roms/Tetris.gb");
    ASSERT(cartridge.has_value());
    Bus bus(std::move(*cartridge));

    // Post-boot state has the APU powered on with channel 1 flagged active.
    ASSERT(bus.Read(0xFF26) == 0xF1);
    bus.Write(0xFF26, 0x00);
    ASSERT(bus.Read(0xFF26) == 0x70);
    bus.Write(0xFF26, 0x80);
    ASSERT(bus.Read(0xFF26) == 0xF0);
    bus.Write(0xFF24, 0xAB);
    ASSERT(bus.Read(0xFF24) == 0xAB);
    ASSERT(bus.GetAPU().Read(0xFF24) == 0xAB);
    bus.Write(0xFF10, 0x7F);
    ASSERT(bus.Read(0xFF10) == 0xFF);
    ASSERT(bus.GetAPU().Read(0xFF10) == 0xFF);
    bus.Write(0xFF30, 0x5A);
    ASSERT(bus.Read(0xFF30) == 0x5A);
    ASSERT(bus.GetAPU().Read(0xFF30) == 0x5A);

    // Serial output and timer registers keep their own routes.
    bus.Write(0xFF05, 0x12);
    ASSERT(bus.Read(0xFF05) == 0x12);
    bus.Write(0xFF01, 0x42);
    bus.Write(0xFF02, 0x81);
    ASSERT(bus.SerialOutput().size() == 1);
    ASSERT(bus.SerialOutput()[0] == 'B');
    ASSERT(bus.Read(0xFF01) == 0xFF);

    bus.GetAPU().ClearSamples();
    bus.GetAPU().SetRecording(true);
    bus.Tick(1000);
    ASSERT(!bus.GetAPU().Samples().empty());

    bus.Reset();
    ASSERT(bus.Read(0xFF26) == 0xF1);
    ASSERT(bus.GetAPU().Samples().empty());
}

void TestTetrisAudioRecording()
{
    auto cartridge = Cartridge::Load("roms/Tetris.gb");
    ASSERT(cartridge.has_value());
    System system(std::move(*cartridge));
    APU &apu = system.GetBus().GetAPU();
    apu.ClearSamples();
    apu.SetRecording(true);

    constexpr unsigned kFrames = 60;
    system.RunFrames(kFrames);
    const std::vector<StereoSample> &samples = apu.Samples();
    ASSERT(!samples.empty());

    const double expected =
        static_cast<double>(kFrames) * 70224.0 / static_cast<double>(APU::kClockRate) * 44100.0;
    const double actual = static_cast<double>(samples.size());
    // Tetris briefly disables the LCD during boot, so System::RunFrames spends
    // extra cycles waiting for the first enabled PPU frames; audio keeps
    // ticking during that time, so allow roughly one fifth of a run's drift.
    ASSERT(std::abs(actual - expected) < expected * 0.2);

    int peak = 0;
    bool has_left = false;
    bool has_right = false;
    for (const StereoSample &sample : samples)
    {
        peak = std::max(peak, std::abs(static_cast<int>(sample.left)));
        peak = std::max(peak, std::abs(static_cast<int>(sample.right)));
        has_left = has_left || sample.left != 0;
        has_right = has_right || sample.right != 0;
    }
    ASSERT(peak > 0);
    ASSERT(has_left);
    ASSERT(has_right);

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "lameboy_tetris_audio_test.wav";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    ASSERT(apu.SaveWav(path));
    const std::vector<Byte> data = ReadFile(path);
    CheckWavHeader(data, static_cast<std::uint32_t>(samples.size() * 4));
    std::filesystem::remove(path, ignored);
}

} // namespace

int main()
{
    TestRegistersAndPower();
    TestLengthCounter();
    TestEnvelope();
    TestSweep();
    TestWaveChannel();
    TestNoiseChannel();
    TestMixer();
    TestWavWriter();
    TestBusIntegration();
    TestTetrisAudioRecording();

    std::printf("All APU tests passed.\n");
    return 0;
}
