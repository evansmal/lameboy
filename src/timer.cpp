#include "timer.hpp"

#include <array>

namespace
{

// TAC clock-select bits mapped to the divider bit that clocks TIMA.
constexpr std::array<unsigned, 4> kClockBits{9, 3, 5, 7};

constexpr Word kDividerRegister = 0xFF04;
constexpr Word kCounterRegister = 0xFF05;
constexpr Word kModuloRegister = 0xFF06;
constexpr Word kControlRegister = 0xFF07;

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
}

void Timer::Tick(unsigned cycles) noexcept
{
    for (unsigned cycle = 0; cycle < cycles; ++cycle)
    {
        const bool before = SelectedLine();
        divider_ = static_cast<Word>(divider_ + 1);
        const bool after = SelectedLine();

        if (before && !after)
        {
            IncrementCounter();
        }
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
        tima_ = value;
        break;
    case kModuloRegister:
        tma_ = value;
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
        tima_ = tma_;
        if (on_interrupt)
        {
            on_interrupt();
        }
    }
}

TimerState Timer::CaptureState() const noexcept
{
    TimerState state;
    state.divider = divider_;
    state.tima = tima_;
    state.tma = tma_;
    state.tac = tac_;
    return state;
}

void Timer::RestoreState(const TimerState &state) noexcept
{
    divider_ = state.divider;
    tima_ = state.tima;
    tma_ = state.tma;
    tac_ = state.tac;
}
