#pragma once

#include <functional>

#include "types.hpp"

class Timer
{
public:
    std::function<void()> on_interrupt;

    Timer();

    void Reset();
    void Tick(unsigned cycles);

    // Memory-mapped registers FF04-FF07.
    Byte Read(Word address) const;
    void Write(Word address, Byte value);

    [[nodiscard]] Byte Divider() const { return static_cast<Byte>(divider_ >> 8); }
    [[nodiscard]] Byte Counter() const { return tima_; }
    [[nodiscard]] Byte Modulo() const { return tma_; }
    [[nodiscard]] Byte Control() const { return tac_; }

private:
    void IncrementCounter();

    Word divider_ = 0;
    Byte tima_ = 0;
    Byte tma_ = 0;
    Byte tac_ = 0;
    unsigned overflow_delay_ = 0;
};
