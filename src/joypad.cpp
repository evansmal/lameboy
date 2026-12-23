#include "joypad.hpp"

#include <utility>

Joypad::Joypad() noexcept
{
    Reset();
}

void Joypad::Reset() noexcept
{
    select_ = 0x30;
    pressed_.reset();
    previous_low_ = false;
}

void Joypad::ResetPostBoot() noexcept
{
    Reset();
    select_ = 0x00;
}

Byte Joypad::Read() const noexcept
{
    return static_cast<Byte>(0xC0 | (select_ & 0x30) | SelectedLines());
}

void Joypad::Write(Byte value) noexcept
{
    select_ = static_cast<Byte>(value & 0x30);
    UpdateInterrupt();
}

void Joypad::SetButton(Button button, bool pressed) noexcept
{
    pressed_.set(std::to_underlying(button), pressed);
    UpdateInterrupt();
}

bool Joypad::IsPressed(Button button) const noexcept
{
    return pressed_.test(std::to_underlying(button));
}

Byte Joypad::PressedMask() const noexcept
{
    return static_cast<Byte>(pressed_.to_ulong());
}

Byte Joypad::SelectedLines() const noexcept
{
    const Byte mask = PressedMask();
    Byte lines = 0x0F;

    if ((select_ & 0x10) == 0)
    {
        // Direction buttons: Right, Left, Up, Down map to bits 0-3.
        lines = static_cast<Byte>(lines & static_cast<Byte>(~mask));
    }
    if ((select_ & 0x20) == 0)
    {
        // Action buttons: A, B, Select, Start map to bits 0-3.
        lines = static_cast<Byte>(lines & static_cast<Byte>(~(mask >> 4)));
    }

    return static_cast<Byte>(lines & 0x0F);
}

void Joypad::UpdateInterrupt() noexcept
{
    const bool active = SelectedLines() != 0x0F;
    if (active && !previous_low_ && on_interrupt)
    {
        on_interrupt();
    }
    previous_low_ = active;
}

JoypadState Joypad::CaptureState() const noexcept
{
    JoypadState state;
    state.select = select_;
    state.pressed = static_cast<Byte>(pressed_.to_ulong());
    state.previous_low = previous_low_;
    return state;
}

void Joypad::RestoreState(const JoypadState &state) noexcept
{
    select_ = state.select;
    pressed_ = std::bitset<8>(state.pressed);
    previous_low_ = state.previous_low;
}
