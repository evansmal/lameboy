#include "timer.hpp"

#include <array>

namespace
{

// TAC clock-select bits mapped to the divider bit that clocks TIMA.
constexpr std::array<unsigned, 4> kClockBits{9, 3, 5, 7};

// DIV high byte 0xAB as at DMG boot hand-off; low byte places the next
// increment 52 T-cycles after PC=0x0100, matching Mooneye boot_div timing.
constexpr Word kPostBootDivider = 0xABCC;

constexpr Word kDividerRegister = 0xFF04;
constexpr Word kCounterRegister = 0xFF05;
constexpr Word kModuloRegister = 0xFF06;
constexpr Word kControlRegister = 0xFF07;
constexpr Byte kReloadDelayCycles = 4;

} // namespace

Timer::Timer() noexcept
{
    Reset();
}

void Timer::Reset() noexcept
{
    divider_ = 0;
    tima_ = 0;
    tma_ = 0;
    tac_ = 0;
    reload_pending_ = false;
    reload_delay_ = 0;
    reload_cycle_ = false;
}

void Timer::ResetPostBoot() noexcept
{
    divider_ = kPostBootDivider;
    tima_ = 0;
    tma_ = 0;
    tac_ = 0;
}

void Timer::Tick(unsigned cycles) noexcept
{
    for (unsigned cycle = 0; cycle < cycles; ++cycle)
    {
        // The reload-cycle behavior applies only to writes made on the same
        // T-cycle that the delayed reload occurred.
        reload_cycle_ = false;
        AdvanceReload();

        const bool before = SelectedLine();
        divider_ = static_cast<Word>(divider_ + 1);
        const bool after = SelectedLine();

        if (before && !after)
        {
            IncrementCounter();
        }
    }
}

void Timer::AdvanceReload() noexcept
{
    if (!reload_pending_)
    {
        return;
    }

    if (reload_delay_ > 1)
    {
        --reload_delay_;
        return;
    }

    reload_pending_ = false;
    reload_delay_ = 0;
    reload_cycle_ = true;
    tima_ = tma_;
    if (on_interrupt)
    {
        on_interrupt();
    }
}

Byte Timer::Read(Word address) const noexcept
{
    switch (address)
    {
    case kDividerRegister:
        return Divider();
    case kCounterRegister:
        return tima_;
    case kModuloRegister:
        return tma_;
    case kControlRegister:
        return static_cast<Byte>(0xF8 | (tac_ & 0x07));
    default:
        return 0xFF;
    }
}

void Timer::Write(Word address, Byte value) noexcept
{
    switch (address)
    {
    case kDividerRegister:
    {
        const bool before = SelectedLine();
        divider_ = 0;
        const bool after = SelectedLine();
        if (before && !after)
        {
            IncrementCounter();
        }
        break;
    }
    case kCounterRegister:
        // A write during the pending reload delay cancels the reload and the
        // interrupt. On the reload cycle itself the load wins.
        if (!reload_cycle_)
        {
            tima_ = value;
            reload_pending_ = false;
            reload_delay_ = 0;
        }
        break;
    case kModuloRegister:
        tma_ = value;
        if (reload_cycle_)
        {
            tima_ = value;
        }
        break;
    case kControlRegister:
    {
        const bool before = SelectedLine();
        tac_ = static_cast<Byte>(value & 0x07);
        const bool after = SelectedLine();
        if (before && !after)
        {
            IncrementCounter();
        }
        break;
    }
    default:
        break;
    }
}

bool Timer::SelectedLine() const noexcept
{
    if ((tac_ & 0x04) == 0)
    {
        return false;
    }

    const unsigned bit = kClockBits[tac_ & 0x03];
    return ((divider_ >> bit) & 1u) != 0;
}

void Timer::IncrementCounter() noexcept
{
    tima_ = static_cast<Byte>(tima_ + 1);
    if (tima_ == 0)
    {
        reload_pending_ = true;
        reload_delay_ = kReloadDelayCycles;
        reload_cycle_ = false;
    }
}

TimerState Timer::CaptureState() const noexcept
{
    TimerState state;
    state.divider = divider_;
    state.tima = tima_;
    state.tma = tma_;
    state.tac = tac_;
    state.reload_pending = reload_pending_;
    state.reload_delay = reload_delay_;
    state.reload_cycle = reload_cycle_;
    return state;
}

void Timer::RestoreState(const TimerState &state) noexcept
{
    divider_ = state.divider;
    tima_ = state.tima;
    tma_ = state.tma;
    tac_ = state.tac;
    reload_pending_ = state.reload_pending;
    reload_delay_ = state.reload_delay;
    reload_cycle_ = state.reload_cycle;
}
