#pragma once

#include <array>
#include <optional>
#include <string>

#include "apu.hpp"
#include "bootrom.hpp"
#include "cartridge.hpp"
#include "joypad.hpp"
#include "memory.hpp"
#include "ppu.hpp"
#include "timer.hpp"
#include "types.hpp"

class Bus final : public Memory, public PpuMemory
{
public:
    explicit Bus(Cartridge cartridge, std::optional<BootRom> boot_rom = std::nullopt);

    // Resets memory and peripherals to the power-on state. With a boot ROM
    // loaded this is the pre-boot powered-off state and the boot ROM mapping
    // is re-enabled; without one it is the existing post-boot DMG state.
    void Reset() noexcept;

    // Memory interface used by CPU.
    Byte Read(Word address) noexcept override;
    void Write(Word address, Byte value) noexcept override;

    // PpuMemory interface.
    Byte ReadVram(Word address) noexcept override;
    Byte ReadOam(Word address) noexcept override;
    void RequestInterrupt(Interrupt interrupt) noexcept override;

    void Tick(unsigned cycles) noexcept override;
    void TickCpuCycle(unsigned cycles) noexcept override;

    [[nodiscard]] const Cartridge &GetCartridge() const noexcept { return cartridge_; }
    [[nodiscard]] Cartridge &GetCartridge() noexcept { return cartridge_; }
    [[nodiscard]] PPU &GetPPU() noexcept { return ppu_; }
    [[nodiscard]] const PPU &GetPPU() const noexcept { return ppu_; }
    [[nodiscard]] Timer &GetTimer() noexcept { return timer_; }
    [[nodiscard]] Joypad &GetJoypad() noexcept { return joypad_; }
    [[nodiscard]] bool HasBootRom() const noexcept { return boot_rom_.has_value(); }
    [[nodiscard]] bool BootRomEnabled() const noexcept { return boot_rom_enabled_; }
    [[nodiscard]] const BootRom *GetBootRom() const noexcept
    {
        return boot_rom_ ? &*boot_rom_ : nullptr;
    }
    [[nodiscard]] APU &GetAPU() noexcept { return apu_; }
    [[nodiscard]] const APU &GetAPU() const noexcept { return apu_; }
    [[nodiscard]] bool DmaActive() const noexcept { return dma_active_; }

    // Output captured from serial transfers (Blargg test ROMs etc.).
    [[nodiscard]] const std::string &SerialOutput() const noexcept { return serial_output_; }
    void ClearSerialOutput() noexcept { serial_output_.clear(); }

    [[nodiscard]] const Joypad &GetJoypad() const noexcept { return joypad_; }
    [[nodiscard]] const Timer &GetTimer() const noexcept { return timer_; }

    [[nodiscard]] BusState CaptureState() const;
    void RestoreState(const BusState &state) noexcept;

private:
    Byte ReadIo(Word address) noexcept;
    void WriteIo(Word address, Byte value) noexcept;
    void StartDma(Byte value) noexcept;
    void AdvanceDma(unsigned cycles) noexcept;
    void StepDmaMcycle() noexcept;
    void AdvanceSerial(unsigned cycles) noexcept;
    [[nodiscard]] bool CpuOamBlocked() const noexcept;

    Cartridge cartridge_;
    std::optional<BootRom> boot_rom_;
    PPU ppu_;
    Timer timer_;
    Joypad joypad_;
    APU apu_;

    std::array<Byte, 0x2000> vram_{};
    std::array<Byte, 0x2000> wram_{};
    std::array<Byte, 0xA0> oam_{};
    std::array<Byte, 0x7F> hram_{};
    std::array<Byte, 0x80> io_{};

    bool boot_rom_enabled_ = false;
    Byte interrupt_enable_ = 0;
    Byte interrupt_flags_ = 0;
    Byte serial_data_ = 0;
    Byte serial_control_ = 0;
    Byte serial_bits_remaining_ = 0;
    unsigned serial_clock_countdown_ = 0;
    Byte dma_register_ = 0;

    // OAM DMA state: one M-cycle startup delay followed by 160 M-cycle byte
    // transfers. `dma_accumulator_` counts T-cycles toward the next M-cycle.
    bool dma_active_ = false;
    bool dma_started_this_cycle_ = false;
    bool dma_restarted_ = false;
    bool dma_startup_accessible_ = false;
    Byte dma_startup_mcycles_ = 0;
    Word dma_index_ = 0;
    Byte dma_accumulator_ = 0;

    std::string serial_output_;
};
