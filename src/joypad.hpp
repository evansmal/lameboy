#pragma once

#include <functional>

#include "types.hpp"

enum class Button : Byte
{
    Right = 0,
    Left = 1,
    Up = 2,
    Down = 3,
    A = 4,
    B = 5,
    Select = 6,
    Start = 7,
};

class Joypad
{
public:
    std::function<void()> on_interrupt;

    Joypad();

    void Reset();

    // Memory-mapped register FF00.
    Byte Read() const;
    void Write(Byte value);

    void SetButton(Button button, bool pressed);
    [[nodiscard]] bool IsPressed(Button button) const;

private:
    [[nodiscard]] Byte SelectedLines() const;
    void UpdateInterrupt();

    Byte select_ = 0x30;
    Byte pressed_ = 0;
    bool previous_low_ = false;
};
