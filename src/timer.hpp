#pragma once

#include <functional>

#include "state.hpp"
#include "types.hpp"

class Timer
{
public:
    std::function<void()> on_interrupt;

    Timer() noexcept;

    void Reset() noexcept;
    // DMG post-boot state: DIV starts at 0xAB with a phase that places the
    // first instruction fetch at PC=0x0100 at the hardware hand-off point.
    void ResetPostBoot() noexcept;
    void Tick(unsigned cycles) noexcept;

    // Memory-mapped registers FF04-FF07.
    [[nodiscard]] Byte Read(Word address) const noexcept;
    void Write(Word address, Byte value) noexcept;

    [[nodiscard]] Byte Divider() const noexcept { return static_cast<Byte>(divider_ >> 8); }
    [[nodiscard]] Byte Counter() const noexcept { return tima_; }
    [[nodiscard]] Byte Modulo() const noexcept { return tma_; }
    [[nodiscard]] Byte Control() const noexcept { return tac_; }

    [[nodiscard]] TimerState CaptureState() const noexcept;
    void RestoreState(const TimerState &state) noexcept;

private:
    [[nodiscard]] bool SelectedLine() const noexcept;
    void IncrementCounter() noexcept;
    void AdvanceReload() noexcept;

    Word divider_ = 0;
    Byte tima_ = 0;
    Byte tma_ = 0;
    Byte tac_ = 0;

    // TIMA overflow: TIMA reads 0 for 4 T-cycles, then reloads from TMA and
    // raises the timer interrupt on the reload cycle. A TIMA write during the
    // delay cancels the pending reload; a TIMA write on the reload cycle
    // itself is ignored, while a TMA write on that cycle is also copied into
    // TIMA.
    bool reload_pending_ = false;
    Byte reload_delay_ = 0;
    bool reload_cycle_ = false;
};
