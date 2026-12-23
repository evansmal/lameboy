#pragma once

#include <cstddef>

#include "bus.hpp"
#include "cpu.hpp"

class System
{
public:
    explicit System(Cartridge cartridge);

    void Reset();

    // Execute a single CPU step and advance peripherals.
    unsigned Step();

    // Run until the PPU completes one frame.
    void RunFrame();
    void RunFrames(unsigned count);

    [[nodiscard]] CPU &GetCPU() { return cpu_; }
    [[nodiscard]] const CPU &GetCPU() const { return cpu_; }
    [[nodiscard]] Bus &GetBus() { return bus_; }
    [[nodiscard]] const Bus &GetBus() const { return bus_; }
    [[nodiscard]] const PPU &GetPPU() const { return bus_.GetPPU(); }

private:
    Bus bus_;
    CPU cpu_;
    std::size_t instruction_count_ = 0;
};
