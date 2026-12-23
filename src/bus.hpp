#pragma once

#include <array>
#include <string>

#include "cartridge.hpp"
#include "joypad.hpp"
#include "memory.hpp"
#include "ppu.hpp"
#include "timer.hpp"
#include "types.hpp"

class Bus : public Memory, public PpuMemory
{
public:
    explicit Bus(Cartridge cartridge);

    // Memory interface used by CPU.
    Byte Read(Word address) override;
    void Write(Word address, Byte value) override;

    // PpuMemory interface.
    Byte ReadVram(Word address) override;
    Byte ReadOam(Word address) override;
    void RequestInterrupt(Interrupt interrupt) override;

    void Tick(unsigned cycles);

    [[nodiscard]] const Cartridge &GetCartridge() const { return cartridge_; }
    [[nodiscard]] Cartridge &GetCartridge() { return cartridge_; }
    [[nodiscard]] PPU &GetPPU() { return ppu_; }
    [[nodiscard]] const PPU &GetPPU() const { return ppu_; }
    [[nodiscard]] Timer &GetTimer() { return timer_; }
    [[nodiscard]] Joypad &GetJoypad() { return joypad_; }

    // Output captured from serial transfers (Blargg test ROMs etc.).
    [[nodiscard]] const std::string &SerialOutput() const { return serial_output_; }
    void ClearSerialOutput() { serial_output_.clear(); }

private:
    Byte ReadIo(Word address);
    void WriteIo(Word address, Byte value);
    void StartDma(Byte value);

    Cartridge cartridge_;
    PPU ppu_;
    Timer timer_;
    Joypad joypad_;

    std::array<Byte, 0x2000> vram_{};
    std::array<Byte, 0x2000> wram_{};
    std::array<Byte, 0xA0> oam_{};
    std::array<Byte, 0x7F> hram_{};
    std::array<Byte, 0x80> io_{};

    Byte interrupt_enable_ = 0;
    Byte interrupt_flags_ = 0;
    Byte serial_data_ = 0;
    Byte serial_control_ = 0;
    Byte dma_register_ = 0;
    std::string serial_output_;
};
