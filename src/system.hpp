#pragma once

#include <cstddef>

#include "bus.hpp"
#include "cpu.hpp"

class System final
{
public:
    explicit System(Cartridge cartridge);

    void Reset() noexcept;

    // Execute a single CPU step and advance peripherals.
    [[nodiscard]] unsigned Step() noexcept;

    // Run until the PPU completes one frame.
    void RunFrame();
    void RunFrames(unsigned count);

    [[nodiscard]] CPU &GetCPU() noexcept { return cpu_; }
    [[nodiscard]] const CPU &GetCPU() const noexcept { return cpu_; }
    [[nodiscard]] Bus &GetBus() noexcept { return bus_; }
    [[nodiscard]] const Bus &GetBus() const noexcept { return bus_; }
    [[nodiscard]] const PPU &GetPPU() const noexcept { return bus_.GetPPU(); }
    [[nodiscard]] std::size_t InstructionCount() const noexcept { return instruction_count_; }

private:
    Bus bus_;
    CPU cpu_;
    std::size_t instruction_count_ = 0;
};
