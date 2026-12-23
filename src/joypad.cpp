#include "joypad.hpp"

// TEMPORARY STUB - replaced by implementation.
Joypad::Joypad() = default;
void Joypad::Reset() {}
Byte Joypad::Read() const { return 0xCF; }
void Joypad::Write(Byte) {}
void Joypad::SetButton(Button, bool) {}
bool Joypad::IsPressed(Button) const { return false; }
Byte Joypad::SelectedLines() const { return 0; }
void Joypad::UpdateInterrupt() {}
