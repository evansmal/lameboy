#include "bus.hpp"

#include <algorithm>
#include <utility>

namespace
{

constexpr Word kRomWindowEnd = 0x7FFF;
constexpr Word kBootRomEnd = 0x00FF;
constexpr Word kVramStart = 0x8000;
constexpr Word kVramEnd = 0x9FFF;
constexpr Word kCartRamEnd = 0xBFFF;
constexpr Word kWramStart = 0xC000;
constexpr Word kWramEnd = 0xDFFF;
constexpr Word kEchoStart = 0xE000;
constexpr Word kEchoEnd = 0xFDFF;
constexpr Word kOamStart = 0xFE00;
constexpr Word kOamEnd = 0xFE9F;
constexpr Word kIoStart = 0xFF00;
constexpr Word kIoEnd = 0xFF7F;
constexpr Word kHramStart = 0xFF80;
constexpr Word kHramEnd = 0xFFFE;

constexpr Word kJoypadRegister = 0xFF00;
constexpr Word kSerialDataRegister = 0xFF01;
constexpr Word kSerialControlRegister = 0xFF02;
constexpr Word kDividerRegister = 0xFF04;
constexpr Word kTimerRegisterEnd = 0xFF07;
constexpr Word kInterruptFlagsRegister = 0xFF0F;
constexpr Word kApuRegisterStart = 0xFF10;
constexpr Word kApuRegisterEnd = 0xFF3F;
constexpr Word kPpuRegisterStart = 0xFF40;
constexpr Word kPpuRegisterEnd = 0xFF4B;
constexpr Word kDmaRegister = 0xFF46;
constexpr Word kBootRomDisableRegister = 0xFF50;

// At cartridge entry after the DMG boot ROM the internal serial clock edges
// occur on a 512 T-cycle grid whose next edge is 52 T-cycles away
// (Mooneye serial/boot_sclk_align-dmgABCmgb: the eighth edge lands at 4148).
constexpr unsigned kSerialClockPeriod = 512;
constexpr unsigned kSerialPostBootPhase = 52;

} // namespace

Bus::Bus(Cartridge cartridge, std::optional<BootRom> boot_rom)
    : cartridge_(std::move(cartridge)),
      boot_rom_(std::move(boot_rom)),
      ppu_(*this),
      timer_(),
      joypad_(),
      apu_()
{
    serial_output_.reserve(256);
    timer_.on_interrupt = [this]() noexcept { RequestInterrupt(Interrupt::Timer); };
    joypad_.on_interrupt = [this]() noexcept { RequestInterrupt(Interrupt::Joypad); };
    Reset();
}

void Bus::Reset() noexcept
{
    vram_.fill(0);
    wram_.fill(0);
    oam_.fill(0);
    hram_.fill(0);
    io_.fill(0xFF);
    boot_rom_enabled_ = boot_rom_.has_value();
    interrupt_enable_ = 0;
    interrupt_flags_ = 0;
    serial_data_ = 0;
    serial_control_ = 0;
    serial_bits_remaining_ = 0;
    serial_clock_countdown_ = kSerialPostBootPhase;
    dma_register_ = 0;
    dma_active_ = false;
    dma_started_this_cycle_ = false;
    dma_restarted_ = false;
    dma_startup_accessible_ = false;
    dma_startup_mcycles_ = 0;
    dma_index_ = 0;
    dma_accumulator_ = 0;
    serial_output_.clear();
    if (boot_rom_enabled_)
    {
        ppu_.ResetPreBoot();
        timer_.Reset();
        joypad_.Reset();
        apu_.Reset();
    }
    else
    {
        // Hardware hand-off state left by the DMG boot ROM.
        ppu_.Reset();
        timer_.ResetPostBoot();
        joypad_.ResetPostBoot();
        apu_.ResetPostBoot();
        interrupt_flags_ = 0x01; // VBlank flag set at hand-off.
        dma_register_ = 0xFF;
    }
}

Byte Bus::Read(Word address) noexcept
{
    if (address <= kRomWindowEnd) [[likely]]
    {
        if (boot_rom_enabled_ && address <= kBootRomEnd)
        {
            return (*boot_rom_)[address];
        }
        return cartridge_.Read(address);
    }
    if (address <= kVramEnd)
    {
        if (ppu_.BlocksCpuVramAccess())
        {
            return 0xFF;
        }
        return vram_[address - kVramStart];
    }
    if (address <= kCartRamEnd)
    {
        return cartridge_.ReadRam(address);
    }
    if (address <= kWramEnd)
    {
        return wram_[address - kWramStart];
    }
    if (address <= kEchoEnd)
    {
        return wram_[(address - kEchoStart) & 0x1FFF];
    }
    if (address <= kOamEnd)
    {
        if (CpuOamBlocked())
        {
            return 0xFF;
        }
        return oam_[address - kOamStart];
    }
    if (address < kIoStart)
    {
        return 0x00;
    }
    if (address <= kIoEnd)
    {
        return ReadIo(address);
    }
    if (address <= kHramEnd)
    {
        return hram_[address - kHramStart];
    }
    return interrupt_enable_;
}

void Bus::Write(Word address, Byte value) noexcept
{
    if (address <= kRomWindowEnd) [[likely]]
    {
        cartridge_.Write(address, value);
        return;
    }
    if (address <= kVramEnd)
    {
        if (!ppu_.BlocksCpuVramWriteAccess())
        {
            vram_[address - kVramStart] = value;
        }
        return;
    }
    if (address <= kCartRamEnd)
    {
        cartridge_.WriteRam(address, value);
        return;
    }
    if (address <= kWramEnd)
    {
        wram_[address - kWramStart] = value;
        return;
    }
    if (address <= kEchoEnd)
    {
        wram_[(address - kEchoStart) & 0x1FFF] = value;
        return;
    }
    if (address <= kOamEnd)
    {
        // DMG OAM access restrictions: writes during mode 2/3 or OAM DMA are
        // ignored, except that the final M-cycle of mode 2 permits writes.
        // The separate DMG OAM row-corruption side effect is not modelled.
        if ((dma_active_ && !dma_startup_accessible_) ||
            ppu_.BlocksCpuOamWriteAccess())
        {
            return;
        }
        oam_[address - kOamStart] = value;
        return;
    }
    if (address < kIoStart)
    {
        return;
    }
    if (address <= kIoEnd)
    {
        WriteIo(address, value);
        return;
    }
    if (address <= kHramEnd)
    {
        hram_[address - kHramStart] = value;
        return;
    }
    interrupt_enable_ = value;
}

Byte Bus::ReadVram(Word address) noexcept
{
    return vram_[address & 0x1FFF];
}

Byte Bus::ReadOam(Word address) noexcept
{
    const Word offset = address >= kOamStart ? static_cast<Word>(address - kOamStart) : address;
    return static_cast<std::size_t>(offset) < oam_.size() ? oam_[offset] : 0xFF;
}

void Bus::RequestInterrupt(Interrupt interrupt) noexcept
{
    interrupt_flags_ |= InterruptMask(interrupt);
}

void Bus::Tick(unsigned cycles) noexcept
{
    timer_.Tick(cycles);
    ppu_.Tick(cycles);
    apu_.Tick(cycles);
    AdvanceDma(cycles);
    dma_started_this_cycle_ = false;
    dma_restarted_ = false;
    dma_startup_accessible_ = false;
    AdvanceSerial(cycles);
}

void Bus::TickCpuCycle(unsigned cycles) noexcept
{
    dma_startup_accessible_ = false;
    timer_.Tick(cycles);
    ppu_.Tick(cycles);
    apu_.Tick(cycles);
    if (dma_started_this_cycle_)
    {
        dma_started_this_cycle_ = false;
        dma_startup_accessible_ = !dma_restarted_;
        dma_restarted_ = false;
    }
    else
    {
        AdvanceDma(cycles);
    }
    AdvanceSerial(cycles);
}

void Bus::AdvanceSerial(unsigned cycles) noexcept
{
    while (cycles > 0)
    {
        const unsigned step = std::min(cycles, serial_clock_countdown_);
        cycles -= step;
        serial_clock_countdown_ -= step;
        if (serial_clock_countdown_ != 0)
        {
            continue;
        }
        serial_clock_countdown_ = kSerialClockPeriod;
        if (serial_bits_remaining_ == 0)
        {
            continue;
        }
        --serial_bits_remaining_;
        if (serial_bits_remaining_ == 0)
        {
            RequestInterrupt(Interrupt::Serial);
        }
    }
}

bool Bus::CpuOamBlocked() const noexcept
{
    return (dma_active_ && !dma_startup_accessible_) || ppu_.BlocksCpuOamAccess();
}

Byte Bus::ReadIo(Word address) noexcept
{
    switch (address)
    {
    case kJoypadRegister:
        return joypad_.Read();
    case kSerialDataRegister:
        return serial_data_;
    case kSerialControlRegister:
        // Bits 6-1 are unused and read as 1 on DMG.
        return static_cast<Byte>(0x7E | (serial_control_ & 0x81));
    case kDividerRegister:
    case 0xFF05:
    case 0xFF06:
    case kTimerRegisterEnd:
        return timer_.Read(address);
    case kInterruptFlagsRegister:
        return static_cast<Byte>(interrupt_flags_ | 0xE0);
    case kDmaRegister:
        return dma_register_;
    case kBootRomDisableRegister:
        // Documented emulator behavior: 0x00 while the boot ROM is mapped,
        // 0xFF once disabled (and always 0xFF when no boot ROM was loaded).
        return boot_rom_enabled_ ? 0x00 : 0xFF;
    default:
        break;
    }

    if (address >= kApuRegisterStart && address <= kApuRegisterEnd)
    {
        return apu_.Read(address);
    }
    if (address >= kPpuRegisterStart && address <= kPpuRegisterEnd)
    {
        return ppu_.ReadRegister(address);
    }
    // Unmapped DMG I/O addresses read as 0xFF.
    return 0xFF;
}

void Bus::WriteIo(Word address, Byte value) noexcept
{
    switch (address)
    {
    case kJoypadRegister:
        joypad_.Write(value);
        return;
    case kSerialDataRegister:
        serial_data_ = value;
        return;
    case kSerialControlRegister:
        serial_control_ = static_cast<Byte>(value & 0x81);
        if ((value & 0x81) == 0x81)
        {
            serial_output_.push_back(static_cast<char>(serial_data_));
            serial_data_ = 0xFF;
            serial_control_ = static_cast<Byte>(value & 0x01);
            // Internal-clock transfers complete on the eighth free-running
            // serial clock edge rather than immediately.
            serial_bits_remaining_ = 8;
        }
        return;
    case kDividerRegister:
    case 0xFF05:
    case 0xFF06:
    case kTimerRegisterEnd:
        timer_.Write(address, value);
        return;
    case kInterruptFlagsRegister:
        interrupt_flags_ = static_cast<Byte>(value & 0x1F);
        return;
    case kDmaRegister:
        StartDma(value);
        return;
    case kBootRomDisableRegister:
        // On DMG, writing any value unmaps the boot ROM.
        boot_rom_enabled_ = false;
        return;
    default:
        break;
    }

    if (address >= kApuRegisterStart && address <= kApuRegisterEnd)
    {
        apu_.Write(address, value);
        return;
    }
    if (address >= kPpuRegisterStart && address <= kPpuRegisterEnd)
    {
        ppu_.WriteRegister(address, value);
        return;
    }
    // Writes to unmapped DMG I/O addresses are ignored.
}

void Bus::StartDma(Byte value) noexcept
{
    // Hardware models DMA as a 1 M-cycle startup delay followed by 160
    // M-cycles that copy one byte per cycle from (value << 8) + i into OAM.
    // Writing FF46 while a transfer is active restarts it from byte 0.
    dma_restarted_ = dma_active_;
    dma_register_ = value;
    dma_active_ = true;
    dma_started_this_cycle_ = true;
    dma_startup_accessible_ = false;
    dma_startup_mcycles_ = 1;
    dma_index_ = 0;
    dma_accumulator_ = 0;
}

void Bus::AdvanceDma(unsigned cycles) noexcept
{
    if (!dma_active_)
    {
        return;
    }

    unsigned remaining = cycles;
    while (remaining > 0 && dma_active_)
    {
        const unsigned to_next_mcycle = 4u - dma_accumulator_;
        const unsigned step = std::min(remaining, to_next_mcycle);
        dma_accumulator_ = static_cast<Byte>(dma_accumulator_ + step);
        remaining -= step;

        if (dma_accumulator_ == 4u)
        {
            dma_accumulator_ = 0;
            StepDmaMcycle();
        }
    }
}

void Bus::StepDmaMcycle() noexcept
{
    if (dma_startup_mcycles_ > 0)
    {
        --dma_startup_mcycles_;
        return;
    }

    const Word source = static_cast<Word>(
        (static_cast<unsigned>(dma_register_) << 8) + static_cast<unsigned>(dma_index_));
    // On DMG the DMA source bus maps the FE00-FFFF range to DE00-DFFF
    // (the corresponding WRAM area), so sources >= 0xFE00 mirror WRAM.
    const Word readAddress = source >= kOamStart
                                 ? static_cast<Word>(source - 0x2000u)
                                 : source;
    oam_[dma_index_] = Read(readAddress);

    ++dma_index_;
    if (dma_index_ == oam_.size())
    {
        dma_active_ = false;
        dma_accumulator_ = 0;
    }
}

BusState Bus::CaptureState() const
{
    BusState state;
    state.vram = vram_;
    state.wram = wram_;
    state.oam = oam_;
    state.hram = hram_;
    state.io = io_;
    state.interrupt_enable = interrupt_enable_;
    state.interrupt_flags = interrupt_flags_;
    state.serial_data = serial_data_;
    state.serial_control = serial_control_;
    state.serial_bits_remaining = serial_bits_remaining_;
    state.serial_clock_countdown = serial_clock_countdown_;
    state.dma_register = dma_register_;
    state.dma_active = dma_active_;
    state.dma_startup_mcycles = dma_startup_mcycles_;
    state.dma_index = dma_index_;
    state.dma_accumulator = dma_accumulator_;
    state.boot_rom_enabled = boot_rom_enabled_;
    state.serial_output = serial_output_;
    state.ppu = ppu_.CaptureState();
    state.timer = timer_.CaptureState();
    state.joypad = joypad_.CaptureState();
    state.apu = apu_.CaptureState();
    state.cartridge = cartridge_.CaptureState();
    return state;
}

void Bus::RestoreState(const BusState &state) noexcept
{
    vram_ = state.vram;
    wram_ = state.wram;
    oam_ = state.oam;
    hram_ = state.hram;
    io_ = state.io;
    interrupt_enable_ = state.interrupt_enable;
    interrupt_flags_ = state.interrupt_flags;
    serial_data_ = state.serial_data;
    serial_control_ = state.serial_control;
    serial_bits_remaining_ = state.serial_bits_remaining;
    serial_clock_countdown_ = state.serial_clock_countdown;
    dma_register_ = state.dma_register;
    dma_active_ = state.dma_active;
    dma_started_this_cycle_ = false;
    dma_restarted_ = false;
    dma_startup_accessible_ = false;
    dma_startup_mcycles_ = state.dma_startup_mcycles;
    dma_index_ = state.dma_index;
    dma_accumulator_ = state.dma_accumulator;
    boot_rom_enabled_ = state.boot_rom_enabled;
    serial_output_ = state.serial_output;
    ppu_.RestoreState(state.ppu);
    timer_.RestoreState(state.timer);
    joypad_.RestoreState(state.joypad);
    apu_.RestoreState(state.apu);
    cartridge_.RestoreState(state.cartridge);
}
