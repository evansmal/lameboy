#include "bus.hpp"

#include <array>
#include <cstddef>
#include <format>
#include <iostream>
#include <utility>
#include <vector>

namespace
{
int failures = 0;

#define CHECK(cond)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            std::cerr << std::format("FAIL {}:{}: {}\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

#define CHECK_EQ(actual, expected)                                                                 \
    do                                                                                             \
    {                                                                                              \
        const auto actualValue_ = (actual);                                                        \
        const auto expectedValue_ = (expected);                                                    \
        if (!(actualValue_ == expectedValue_))                                                     \
        {                                                                                          \
            std::cerr << std::format("FAIL {}:{}: {} = {} expected {}\n", __FILE__, __LINE__,    \
                                     #actual, +actualValue_, +expectedValue_);                     \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

Cartridge MakeTestCartridge()
{
    std::vector<Byte> rom(0x8000, 0);
    auto result = Cartridge::FromBytes(std::move(rom));
    if (!result)
    {
        std::cerr << std::format("Failed to build test cartridge: {}\n", result.error());
        ++failures;
        return Cartridge{};
    }
    return std::move(*result);
}

Bus MakeBus()
{
    return Bus(MakeTestCartridge());
}

void TestDmaTimingAndSourceCopy()
{
    Bus bus = MakeBus();
    bus.Write(0xFF40, 0x00); // LCD off: isolate DMA lockout from PPU lockout.

    std::array<Byte, 0xA0> source{};
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        source[i] = static_cast<Byte>((i * 7u + 3u) & 0xFFu);
        bus.Write(static_cast<Word>(0xC000u + i), source[i]);
    }

    bus.Write(0xFF46, 0xC0);
    CHECK(bus.DmaActive());
    CHECK_EQ(bus.Read(0xFF46), 0xC0);

    // A write triggers DMA immediately, but the first byte is not copied until
    // after the 1 M-cycle (4 T-cycle) startup delay.
    CHECK_EQ(bus.ReadOam(0xFE00), 0);
    bus.Tick(4);
    CHECK(bus.DmaActive());
    CHECK_EQ(bus.ReadOam(0xFE00), 0);
    CHECK_EQ(bus.ReadOam(0xFE9F), 0);

    // One byte is copied per M-cycle after startup.
    bus.Tick(4);
    CHECK(bus.DmaActive());
    CHECK_EQ(bus.ReadOam(0xFE00), source[0]);
    CHECK_EQ(bus.ReadOam(0xFE01), 0);

    bus.Tick(4);
    CHECK_EQ(bus.ReadOam(0xFE01), source[1]);

    // Finish the remaining 158 bytes (158 M-cycles = 632 T-cycles).
    bus.Tick(4 * 158);
    CHECK(!bus.DmaActive());
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        CHECK_EQ(bus.ReadOam(static_cast<Word>(0xFE00u + i)), source[i]);
        CHECK_EQ(bus.Read(static_cast<Word>(0xFE00u + i)), source[i]);
    }
}

void TestDmaOamBlockingAndHramAccess()
{
    Bus bus = MakeBus();
    bus.Write(0xFF40, 0x00);

    for (std::size_t i = 0; i < 0xA0; ++i)
    {
        bus.Write(static_cast<Word>(0xC000u + i), static_cast<Byte>(i + 1u));
    }
    bus.Write(0xC000, 0xAA);
    bus.Write(0xFE00, 0x11); // Seed before DMA so lockout is observable.
    CHECK_EQ(bus.Read(0xFE00), 0x11);

    bus.Write(0xFF46, 0xC0);
    CHECK(bus.DmaActive());

    // During startup and transfer, CPU OAM reads return 0xFF and writes are
    // ignored, while HRAM and the DMA register remain accessible.
    CHECK_EQ(bus.Read(0xFE00), 0xFF);
    bus.Write(0xFE00, 0x55);
    CHECK_EQ(bus.ReadOam(0xFE00), 0x11);
    CHECK_EQ(bus.Read(0xFE9F), 0xFF);
    bus.Write(0xFE9F, 0x66);
    CHECK_EQ(bus.ReadOam(0xFE9F), 0);

    bus.Write(0xFF80, 0x5A);
    CHECK_EQ(bus.Read(0xFF80), 0x5A);
    CHECK_EQ(bus.Read(0xFF46), 0xC0);

    // PPU reads bypass the CPU lockout.
    bus.Tick(4);
    bus.Tick(4);
    CHECK_EQ(bus.ReadOam(0xFE00), 0xAA);

    // OAM becomes accessible again once all 160 bytes have been copied.
    bus.Tick(4 * 159);
    CHECK(!bus.DmaActive());
    CHECK_EQ(bus.Read(0xFE00), 0xAA);

    // HRAM writes during DMA were not disturbed by the transfer.
    CHECK_EQ(bus.Read(0xFF80), 0x5A);
}

void TestDmaRestart()
{
    Bus bus = MakeBus();
    bus.Write(0xFF40, 0x00);

    for (std::size_t i = 0; i < 0xA0; ++i)
    {
        bus.Write(static_cast<Word>(0xC000u + i), static_cast<Byte>(0x10u + i));
        bus.Write(static_cast<Word>(0xD000u + i), static_cast<Byte>(0x80u + i));
    }

    bus.Write(0xFF46, 0xC0);
    bus.Tick(4);      // Startup.
    bus.Tick(4 * 3);  // Copy bytes 0..2.
    CHECK_EQ(bus.ReadOam(0xFE00), 0x10);
    CHECK_EQ(bus.ReadOam(0xFE02), 0x12);
    CHECK_EQ(bus.ReadOam(0xFE03), 0);

    // Restart from a new source page. The remainder of the first transfer is
    // abandoned, and the new transfer starts again with a 1 M-cycle delay.
    bus.Write(0xFF46, 0xD0);
    CHECK(bus.DmaActive());
    CHECK_EQ(bus.Read(0xFF46), 0xD0);
    CHECK_EQ(bus.Read(0xFE00), 0xFF);
    CHECK_EQ(bus.ReadOam(0xFE00), 0x10);

    bus.Tick(4);
    CHECK_EQ(bus.ReadOam(0xFE00), 0x10);
    bus.Tick(4);
    CHECK_EQ(bus.ReadOam(0xFE00), 0x80);
    CHECK_EQ(bus.ReadOam(0xFE01), 0x11);
    bus.Tick(4 * 159);
    CHECK(!bus.DmaActive());
    for (std::size_t i = 0; i < 0xA0; ++i)
    {
        CHECK_EQ(bus.ReadOam(static_cast<Word>(0xFE00u + i)),
                 static_cast<Byte>(0x80u + i));
    }
}

void TestOamAccessRestrictedDuringPpuModes()
{
    Bus bus = MakeBus();
    CHECK(bus.GetPPU().LcdEnabled());
    CHECK_EQ(bus.GetPPU().Mode(), 2);
    CHECK(bus.GetPPU().BlocksCpuOamAccess());

    // Mode 2 (OAM scan): CPU reads return 0xFF, writes are ignored.
    bus.Write(0xFE00, 0x42);
    CHECK_EQ(bus.ReadOam(0xFE00), 0);
    CHECK_EQ(bus.Read(0xFE00), 0xFF);

    // Mode 3 (pixel transfer): still locked.
    bus.Tick(79);
    CHECK_EQ(bus.GetPPU().Mode(), 2);
    bus.Tick(1);
    CHECK_EQ(bus.GetPPU().Mode(), 3);
    CHECK(bus.GetPPU().BlocksCpuOamAccess());
    bus.Write(0xFE00, 0x42);
    CHECK_EQ(bus.ReadOam(0xFE00), 0);
    CHECK_EQ(bus.Read(0xFE00), 0xFF);

    // Mode 0 (HBlank): accessible again.
    bus.Tick(172);
    CHECK_EQ(bus.GetPPU().Mode(), 0);
    CHECK(!bus.GetPPU().BlocksCpuOamAccess());
    bus.Write(0xFE00, 0x42);
    CHECK_EQ(bus.ReadOam(0xFE00), 0x42);
    CHECK_EQ(bus.Read(0xFE00), 0x42);

    // LCD disabled: OAM is always accessible.
    bus.Write(0xFF40, 0x00);
    CHECK(!bus.GetPPU().BlocksCpuOamAccess());
    bus.Write(0xFE01, 0x37);
    CHECK_EQ(bus.Read(0xFE01), 0x37);
}
} // namespace

int main()
{
    TestDmaTimingAndSourceCopy();
    TestDmaOamBlockingAndHramAccess();
    TestDmaRestart();
    TestOamAccessRestrictedDuringPpuModes();

    if (failures != 0)
    {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All bus/OAM DMA tests passed\n";
    return 0;
}
