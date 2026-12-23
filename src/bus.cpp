#include "bus.hpp"

#include <utility>

Bus::Bus(Cartridge cartridge)
    : cartridge_(std::move(cartridge)),
      ppu_(*this),
      timer_(),
      joypad_()
{
    io_.fill(0xFF);
    timer_.on_interrupt = [this]() { RequestInterrupt(Interrupt::Timer); };
    joypad_.on_interrupt = [this]() { RequestInterrupt(Interrupt::Joypad); };
}

Byte Bus::Read(Word address)
{
    if (address < 0x8000)
    {
        return cartridge_.Read(address);
    }
    if (address < 0xA000)
    {
        return vram_[address - 0x8000];
    }
    if (address < 0xC000)
    {
        return cartridge_.ReadRam(address);
    }
    if (address < 0xE000)
    {
        return wram_[address - 0xC000];
    }
    if (address < 0xFE00)
    {
        return wram_[(address - 0xE000) & 0x1FFF];
    }
    if (address < 0xFEA0)
    {
        return oam_[address - 0xFE00];
    }
    if (address < 0xFF00)
    {
        return 0x00;
    }
    if (address < 0xFF80)
    {
        return ReadIo(address);
    }
    if (address < 0xFFFF)
    {
        return hram_[address - 0xFF80];
    }
    return interrupt_enable_;
}

void Bus::Write(Word address, Byte value)
{
    if (address < 0x8000)
    {
        cartridge_.Write(address, value);
        return;
    }
    if (address < 0xA000)
    {
        vram_[address - 0x8000] = value;
        return;
    }
    if (address < 0xC000)
    {
        cartridge_.WriteRam(address, value);
        return;
    }
    if (address < 0xE000)
    {
        wram_[address - 0xC000] = value;
        return;
    }
    if (address < 0xFE00)
    {
        wram_[(address - 0xE000) & 0x1FFF] = value;
        return;
    }
    if (address < 0xFEA0)
    {
        oam_[address - 0xFE00] = value;
        return;
    }
    if (address < 0xFF00)
    {
        return;
    }
    if (address < 0xFF80)
    {
        WriteIo(address, value);
        return;
    }
    if (address < 0xFFFF)
    {
        hram_[address - 0xFF80] = value;
        return;
    }
    interrupt_enable_ = value;
}

Byte Bus::ReadVram(Word address)
{
    return vram_[address & 0x1FFF];
}

Byte Bus::ReadOam(Word address)
{
    return oam_[address & 0x9F];
}

void Bus::RequestInterrupt(Interrupt interrupt)
{
    interrupt_flags_ |= InterruptMask(interrupt);
}

void Bus::Tick(unsigned cycles)
{
    timer_.Tick(cycles);
    ppu_.Tick(cycles);
}

Byte Bus::ReadIo(Word address)
{
    switch (address)
    {
    case 0xFF00:
        return joypad_.Read();
    case 0xFF01:
        return serial_data_;
    case 0xFF02:
        return serial_control_;
    case 0xFF04:
    case 0xFF05:
    case 0xFF06:
    case 0xFF07:
        return timer_.Read(address);
    case 0xFF0F:
        return static_cast<Byte>(interrupt_flags_ | 0xE0);
    case 0xFF46:
        return dma_register_;
    default:
        break;
    }

    if (address >= 0xFF40 && address <= 0xFF4B)
    {
        return ppu_.ReadRegister(address);
    }
    return io_[address - 0xFF00];
}

void Bus::WriteIo(Word address, Byte value)
{
    switch (address)
    {
    case 0xFF00:
        joypad_.Write(value);
        return;
    case 0xFF01:
        serial_data_ = value;
        return;
    case 0xFF02:
        serial_control_ = value;
        if ((value & 0x81) == 0x81)
        {
            serial_output_.push_back(static_cast<char>(serial_data_));
            serial_data_ = 0xFF;
            serial_control_ = static_cast<Byte>(value & ~0x80);
            RequestInterrupt(Interrupt::Serial);
        }
        return;
    case 0xFF04:
    case 0xFF05:
    case 0xFF06:
    case 0xFF07:
        timer_.Write(address, value);
        return;
    case 0xFF0F:
        interrupt_flags_ = static_cast<Byte>(value & 0x1F);
        return;
    case 0xFF46:
        StartDma(value);
        return;
    default:
        break;
    }

    if (address >= 0xFF40 && address <= 0xFF4B)
    {
        ppu_.WriteRegister(address, value);
        return;
    }
    io_[address - 0xFF00] = value;
}

void Bus::StartDma(Byte value)
{
    dma_register_ = value;
    const Word source = static_cast<Word>(value) << 8;
    for (Word i = 0; i < 0xA0; ++i)
    {
        oam_[i] = Read(static_cast<Word>(source + i));
    }
}
