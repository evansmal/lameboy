#pragma once

#include <cstddef>
#include <optional>

#include "bootrom.hpp"
#include "bus.hpp"
#include "cpu.hpp"

class System final
{
public:
    // Starts directly in the post-boot DMG state (PC=0x0100).
    explicit System(Cartridge cartridge);
    // When a boot ROM is provided, starts in the powered-on pre-boot state
    // (CPU PC=0, boot ROM mapped at 0x0000-0x00FF, LCD off).
    explicit System(Cartridge cartridge, std::optional<BootRom> boot_rom);

    // Resets to the appropriate start state: pre-boot with the boot ROM
    // re-enabled if one is loaded, otherwise the post-boot DMG state.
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
    [[nodiscard]] bool HasBootRom() const noexcept { return bus_.HasBootRom(); }
    [[nodiscard]] bool BootRomEnabled() const noexcept { return bus_.BootRomEnabled(); }
    [[nodiscard]] std::size_t InstructionCount() const noexcept { return instruction_count_; }

private:
    Bus bus_;
    CPU cpu_;
    std::size_t instruction_count_ = 0;
};
