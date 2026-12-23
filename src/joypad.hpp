#pragma once

#include <bitset>
#include <functional>

#include "state.hpp"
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

    Joypad() noexcept;

    void Reset() noexcept;
    // DMG post-boot state: both button groups selected (P1 reads 0xCF).
    void ResetPostBoot() noexcept;

    // Memory-mapped register FF00.
    [[nodiscard]] Byte Read() const noexcept;
    void Write(Byte value) noexcept;

    void SetButton(Button button, bool pressed) noexcept;
    [[nodiscard]] bool IsPressed(Button button) const noexcept;

    [[nodiscard]] JoypadState CaptureState() const noexcept;
    void RestoreState(const JoypadState &state) noexcept;

private:
    [[nodiscard]] Byte PressedMask() const noexcept;
    [[nodiscard]] Byte SelectedLines() const noexcept;
    void UpdateInterrupt() noexcept;

    Byte select_ = 0x30;
    std::bitset<8> pressed_{};
    bool previous_low_ = false;
};
