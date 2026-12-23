#include <cstdio>
#include <cstdlib>

#include "joypad.hpp"
#include "timer.hpp"

#define ASSERT(condition)                                                             \
    do                                                                                \
    {                                                                                 \
        if (!(condition))                                                             \
        {                                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                             \
        }                                                                             \
    } while (false)

namespace
{
void TestTimerInitialAndReset()
{
    Timer timer;
    ASSERT(timer.Divider() == 0);
    ASSERT(timer.Counter() == 0);
    ASSERT(timer.Modulo() == 0);
    ASSERT(timer.Control() == 0);
    ASSERT(timer.Read(0xFF04) == 0);
    ASSERT(timer.Read(0xFF05) == 0);
    ASSERT(timer.Read(0xFF06) == 0);
    ASSERT(timer.Read(0xFF07) == 0xF8);

    timer.Tick(256);
    ASSERT(timer.Divider() == 1);
    timer.Tick(256 * 255);
    ASSERT(timer.Divider() == 0); // wrapped past 0xFF.

    timer.Write(0xFF05, 0x42);
    timer.Write(0xFF06, 0x99);
    timer.Write(0xFF07, 0x05);
    timer.Write(0xFF04, 0xAB);
    ASSERT(timer.Divider() == 0);
    ASSERT(timer.Counter() == 0x42);
    ASSERT(timer.Modulo() == 0x99);
    ASSERT(timer.Control() == 0x05);
    ASSERT(timer.Read(0xFF07) == 0xFD);

    timer.Reset();
    ASSERT(timer.Divider() == 0);
    ASSERT(timer.Counter() == 0);
    ASSERT(timer.Modulo() == 0);
    ASSERT(timer.Control() == 0);
}

void TestTimerDivider()
{
    Timer timer;
    timer.Tick(1);
    ASSERT(timer.Read(0xFF04) == 0);
    timer.Tick(255);
    ASSERT(timer.Read(0xFF04) == 1);
    timer.Tick(256 * 255);
    ASSERT(timer.Read(0xFF04) == 0);
}

void TestTimerFrequencies()
{
    struct Case
    {
        Byte tac;
        unsigned cycles_per_tick;
    };
    const Case cases[] = {
        {0x04, 1024}, // bit 9
        {0x05, 16},   // bit 3
        {0x06, 64},   // bit 5
        {0x07, 256},  // bit 7
    };

    for (const Case& c : cases)
    {
        Timer timer;
        Byte interrupts = 0;
        timer.on_interrupt = [&interrupts]() { ++interrupts; };
        timer.Write(0xFF07, c.tac);

        timer.Tick(c.cycles_per_tick / 2);
        ASSERT(timer.Counter() == 0);
        timer.Tick(c.cycles_per_tick / 2);
        ASSERT(timer.Counter() == 1);
        ASSERT(timer.Control() == (c.tac & 0x07));

        timer.Tick(c.cycles_per_tick);
        ASSERT(timer.Counter() == 2);

        timer.Tick(c.cycles_per_tick - 1);
        ASSERT(timer.Counter() == 2);
        timer.Tick(1);
        ASSERT(timer.Counter() == 3);
    }
}

void TestTimerDisabled()
{
    Timer timer;
    timer.Write(0xFF05, 0x10);
    timer.Write(0xFF07, 0x00); // disabled, fastest select bits.
    timer.Tick(100000);
    ASSERT(timer.Counter() == 0x10);

    timer.Write(0xFF07, 0x03); // still disabled (bit 2 clear).
    timer.Tick(100000);
    ASSERT(timer.Counter() == 0x10);
}

void TestTimerTacMask()
{
    Timer timer;
    timer.Write(0xFF07, 0xFF);
    ASSERT(timer.Control() == 0x07);
    ASSERT(timer.Read(0xFF07) == 0xFF);

    timer.Write(0xFF07, 0xF8);
    ASSERT(timer.Control() == 0x00);
    ASSERT(timer.Read(0xFF07) == 0xF8);

    timer.Write(0xFF07, 0x05);
    ASSERT(timer.Read(0xFF07) == 0xFD);

    ASSERT(timer.Read(0xFF00) == 0xFF);
    ASSERT(timer.Read(0xFF03) == 0xFF);
    ASSERT(timer.Read(0xFF08) == 0xFF);
}

void TestTimerOverflow()
{
    Timer timer;
    unsigned interrupts = 0;
    timer.on_interrupt = [&interrupts]() { ++interrupts; };

    timer.Write(0xFF07, 0x05); // bit 3, 16 T-cycles.
    timer.Write(0xFF06, 0xFE);
    timer.Write(0xFF05, 0xFF);

    // Overflow at divider edge 16: TIMA reads 00 for 4 T-cycles and the
    // reload (with interrupt) happens on the fourth cycle after overflow.
    timer.Tick(16);
    ASSERT(timer.Counter() == 0x00);
    ASSERT(timer.Modulo() == 0xFE);
    ASSERT(interrupts == 0);
    timer.Tick(3);
    ASSERT(timer.Counter() == 0x00);
    ASSERT(interrupts == 0);
    timer.Tick(1);
    ASSERT(timer.Counter() == 0xFE);
    ASSERT(timer.Modulo() == 0xFE);
    ASSERT(interrupts == 1);

    // Next increment goes FE -> FF, no interrupt.
    timer.Tick(12);
    ASSERT(timer.Counter() == 0xFF);
    ASSERT(interrupts == 1);

    // Next overflow reloads again after the 4-cycle delay.
    timer.Tick(15);
    ASSERT(timer.Counter() == 0xFF);
    ASSERT(interrupts == 1);
    timer.Tick(1);
    ASSERT(timer.Counter() == 0x00);
    ASSERT(interrupts == 1);
    timer.Tick(4);
    ASSERT(timer.Counter() == 0xFE);
    ASSERT(interrupts == 2);

    // Advance past the reload cycle so the next TIMA write is not ignored.
    timer.Tick(1);

    // Writing TIMA directly takes effect and cancels no-op overflow state.
    timer.Write(0xFF05, 0x00);
    ASSERT(timer.Counter() == 0x00);
    ASSERT(timer.Read(0xFF05) == 0x00);

    // Writing TMA changes subsequent reload value.
    timer.Write(0xFF06, 0x77);
    ASSERT(timer.Read(0xFF06) == 0x77);
    timer.Write(0xFF05, 0xFF);
    timer.Tick(16);
    ASSERT(timer.Counter() == 0x77);
    ASSERT(interrupts == 3);

    // TMA = 0x00 overflow reloads to 0.
    timer.Write(0xFF06, 0x00);
    timer.Write(0xFF05, 0xFF);
    timer.Tick(16);
    ASSERT(timer.Counter() == 0x00);
    ASSERT(interrupts == 4);

    // Unknown writes ignored.
    timer.Write(0xFF05, 0x12);
    timer.Write(0x1234, 0x34);
    ASSERT(timer.Counter() == 0x12);
}

void TestTimerReloadWrites()
{
    // A TIMA write immediately after overflow cancels the pending reload and
    // interrupt, and the written value is kept.
    {
        Timer timer;
        unsigned interrupts = 0;
        timer.on_interrupt = [&interrupts]() { ++interrupts; };
        timer.Write(0xFF07, 0x05);
        timer.Write(0xFF06, 0xFE);
        timer.Write(0xFF05, 0xFF);

        timer.Tick(16); // Overflow edge: TIMA = 0, reload pending.
        ASSERT(timer.Counter() == 0x00);
        timer.Write(0xFF05, 0x42);
        ASSERT(timer.Counter() == 0x42);
        timer.Tick(4);
        ASSERT(timer.Counter() == 0x42);
        ASSERT(interrupts == 0);
    }

    // A TIMA write during the reload delay also cancels the reload.
    {
        Timer timer;
        unsigned interrupts = 0;
        timer.on_interrupt = [&interrupts]() { ++interrupts; };
        timer.Write(0xFF07, 0x05);
        timer.Write(0xFF06, 0xFE);
        timer.Write(0xFF05, 0xFF);

        timer.Tick(18);
        ASSERT(timer.Counter() == 0x00);
        timer.Write(0xFF05, 0x55);
        timer.Tick(2);
        ASSERT(timer.Counter() == 0x55);
        ASSERT(interrupts == 0);
    }

    // A TIMA write on the reload cycle itself is ignored and TMA is loaded.
    {
        Timer timer;
        unsigned interrupts = 0;
        timer.on_interrupt = [&interrupts]() { ++interrupts; };
        timer.Write(0xFF07, 0x05);
        timer.Write(0xFF06, 0xFE);
        timer.Write(0xFF05, 0xFF);

        timer.Tick(16);
        timer.Tick(4);
        ASSERT(timer.Counter() == 0xFE);
        ASSERT(interrupts == 1);
        timer.Write(0xFF05, 0x12);
        ASSERT(timer.Counter() == 0xFE);

        // On the following cycle a TIMA write works normally again.
        timer.Tick(1);
        timer.Write(0xFF05, 0x12);
        ASSERT(timer.Counter() == 0x12);
        ASSERT(interrupts == 1);
    }

    // A TMA write during the reload delay is picked up when the reload fires.
    {
        Timer timer;
        unsigned interrupts = 0;
        timer.on_interrupt = [&interrupts]() { ++interrupts; };
        timer.Write(0xFF07, 0x05);
        timer.Write(0xFF06, 0xFE);
        timer.Write(0xFF05, 0xFF);

        timer.Tick(16);
        timer.Write(0xFF06, 0xAB);
        timer.Tick(4);
        ASSERT(timer.Counter() == 0xAB);
        ASSERT(interrupts == 1);
    }

    // A TMA write on the reload cycle is copied into TIMA as well.
    {
        Timer timer;
        unsigned interrupts = 0;
        timer.on_interrupt = [&interrupts]() { ++interrupts; };
        timer.Write(0xFF07, 0x05);
        timer.Write(0xFF06, 0xFE);
        timer.Write(0xFF05, 0xFF);

        timer.Tick(16);
        timer.Tick(4);
        ASSERT(timer.Counter() == 0xFE);
        ASSERT(interrupts == 1);
        timer.Write(0xFF06, 0x77);
        ASSERT(timer.Modulo() == 0x77);
        ASSERT(timer.Counter() == 0x77);

        // After the reload cycle a TMA write no longer changes TIMA.
        timer.Tick(1);
        timer.Write(0xFF06, 0x33);
        ASSERT(timer.Modulo() == 0x33);
        ASSERT(timer.Counter() == 0x77);
    }
}

void TestTimerWriteDivFallingEdge()
{
    Timer timer;
    timer.Write(0xFF07, 0x05); // bit 3, enabled.
    timer.Tick(8);             // divider = 8, bit 3 is high.
    ASSERT(timer.Counter() == 0);
    timer.Write(0xFF04, 0x00); // reset divider: high -> low edge bumps TIMA.
    ASSERT(timer.Divider() == 0);
    ASSERT(timer.Counter() == 1);

    // Reset when selected bit is low causes no edge.
    timer.Reset();
    timer.Write(0xFF07, 0x05);
    timer.Tick(4); // divider = 4, bit 3 low.
    timer.Write(0xFF04, 0x00);
    ASSERT(timer.Counter() == 0);

    // Disabled timer: DIV write never bumps TIMA.
    timer.Reset();
    timer.Tick(8);
    timer.Write(0xFF04, 0x00);
    ASSERT(timer.Counter() == 0);
}

void TestTimerWriteTacFallingEdge()
{
    Timer timer;
    timer.Write(0xFF07, 0x05); // bit 3 enabled.
    timer.Tick(8);             // divider = 8, bit 3 high.
    ASSERT(timer.Counter() == 0);

    // Disabling TAC drops the selected line high -> low.
    timer.Write(0xFF07, 0x00);
    ASSERT(timer.Counter() == 1);

    // Re-enabling when line is high does not create a falling edge.
    timer.Write(0xFF07, 0x05);
    ASSERT(timer.Counter() == 1);
    timer.Write(0xFF07, 0x05);
    ASSERT(timer.Counter() == 1);

    // Switching clock select while high can cause a falling edge depending
    // on the newly selected divider bit. At divider = 8, bit 9 is low.
    timer.Write(0xFF07, 0x04);
    ASSERT(timer.Counter() == 2);

    // Switch from bit 9 (low) to bit 3 (high) is a rising edge: no increment.
    timer.Write(0xFF07, 0x05);
    ASSERT(timer.Counter() == 2);
}

void TestTimerNoCallback()
{
    Timer timer;
    timer.Write(0xFF07, 0x05);
    timer.Write(0xFF06, 0xAA);
    timer.Write(0xFF05, 0xFF);
    timer.Tick(16); // Overflow; must not crash with empty std::function.
    ASSERT(timer.Counter() == 0x00);
    timer.Tick(4); // Reload cycle; must not crash with empty std::function.
    ASSERT(timer.Counter() == 0xAA);
}

void TestJoypadInitialAndSelection()
{
    Joypad joypad;
    ASSERT(joypad.Read() == 0xFF); // both groups unselected.

    joypad.Write(0x00); // both groups selected, no buttons pressed.
    ASSERT(joypad.Read() == 0xCF);

    joypad.Write(0x30);
    ASSERT(joypad.Read() == 0xFF);

    joypad.Write(0x20); // directions selected, actions unselected.
    ASSERT(joypad.Read() == 0xEF);

    joypad.Write(0x10); // actions selected, directions unselected.
    ASSERT(joypad.Read() == 0xDF);

    joypad.Write(0xFF); // only selection bits stored.
    ASSERT(joypad.Read() == 0xFF);
}

void TestJoypadDirectionButtons()
{
    Joypad joypad;
    joypad.Write(0x20); // select directions.

    const Button buttons[] = {Button::Right, Button::Left, Button::Up, Button::Down};
    for (unsigned i = 0; i < 4; ++i)
    {
        joypad.Reset();
        joypad.Write(0x20);
        joypad.SetButton(buttons[i], true);
        ASSERT(joypad.IsPressed(buttons[i]));
        ASSERT(joypad.Read() == static_cast<Byte>(0xEF & ~(1u << i)));

        joypad.SetButton(buttons[i], false);
        ASSERT(!joypad.IsPressed(buttons[i]));
        ASSERT(joypad.Read() == 0xEF);
    }

    // Pressing with both groups selected shows direction lines.
    joypad.Write(0x00);
    joypad.SetButton(Button::Down, true);
    ASSERT(joypad.Read() == 0xC7);
}

void TestJoypadActionButtons()
{
    Joypad joypad;
    joypad.Write(0x10); // select actions.

    const Button buttons[] = {Button::A, Button::B, Button::Select, Button::Start};
    for (unsigned i = 0; i < 4; ++i)
    {
        joypad.Reset();
        joypad.Write(0x10);
        joypad.SetButton(buttons[i], true);
        ASSERT(joypad.IsPressed(buttons[i]));
        ASSERT(joypad.Read() == static_cast<Byte>(0xDF & ~(1u << i)));

        joypad.SetButton(buttons[i], false);
        ASSERT(!joypad.IsPressed(buttons[i]));
        ASSERT(joypad.Read() == 0xDF);
    }
}

void TestJoypadUnselectedGroup()
{
    Joypad joypad;
    joypad.Write(0x20); // directions selected.
    joypad.SetButton(Button::A, true);
    joypad.SetButton(Button::Start, true);
    ASSERT(joypad.IsPressed(Button::A));
    ASSERT(joypad.IsPressed(Button::Start));
    ASSERT(joypad.Read() == 0xEF);

    joypad.Write(0x10); // actions selected: now A=bit0, Start=bit3 low.
    ASSERT(joypad.Read() == static_cast<Byte>(0xDF & ~0x09));

    // Both groups selected: OR of lines (AND active-low).
    joypad.SetButton(Button::Right, true);
    joypad.Write(0x00);
    ASSERT(joypad.Read() == static_cast<Byte>(0xC0 | (0x0F & ~0x09 & ~0x01)));
}

void TestJoypadInterrupts()
{
    Joypad joypad;
    unsigned interrupts = 0;
    joypad.on_interrupt = [&interrupts]() { ++interrupts; };
    joypad.Write(0x20); // select directions.

    joypad.SetButton(Button::Right, true);
    ASSERT(interrupts == 1);
    // Holding does not repeat.
    joypad.SetButton(Button::Right, true);
    ASSERT(interrupts == 1);
    // Pressing another already-selected button while active does not re-trigger.
    joypad.SetButton(Button::Left, true);
    ASSERT(interrupts == 1);
    // Releasing one while another stays held does not re-trigger.
    joypad.SetButton(Button::Right, false);
    ASSERT(interrupts == 1);
    // Releasing last button returns inactive.
    joypad.SetButton(Button::Left, false);
    ASSERT(interrupts == 1);
    // Pressing again triggers.
    joypad.SetButton(Button::Up, true);
    ASSERT(interrupts == 2);
    joypad.SetButton(Button::Up, false);

    // Selecting a group with an already-held button triggers a transition.
    joypad.Reset();
    joypad.Write(0x10); // actions selected, directions unselected.
    joypad.SetButton(Button::A, true); // A is selected now; previous low is false.
    ASSERT(interrupts == 3);
    // Trigger above was from the press; verify switching groups while held.
    joypad.Write(0x20); // directions selected (A no longer selected) -> inactive.
    ASSERT(interrupts == 3);
    joypad.Write(0x10); // reselect actions with A still held -> active transition.
    ASSERT(interrupts == 4);

    // Switching away while held, then releasing, then switching back: inactive.
    joypad.Write(0x20);
    joypad.SetButton(Button::A, false);
    ASSERT(interrupts == 4);
    joypad.Write(0x10);
    ASSERT(interrupts == 4);

    // Interrupt callback unset must not crash.
    Joypad silent;
    silent.Write(0x20);
    silent.SetButton(Button::Right, true);
    silent.SetButton(Button::Right, false);
    ASSERT(silent.Read() == 0xEF);
}

void TestJoypadReset()
{
    Joypad joypad;
    unsigned interrupts = 0;
    joypad.on_interrupt = [&interrupts]() { ++interrupts; };
    joypad.Write(0x00);
    joypad.SetButton(Button::A, true);
    joypad.SetButton(Button::Right, true);
    ASSERT(joypad.IsPressed(Button::A));
    ASSERT(joypad.IsPressed(Button::Right));
    ASSERT(interrupts == 1);

    joypad.Reset();
    ASSERT(!joypad.IsPressed(Button::A));
    ASSERT(!joypad.IsPressed(Button::Right));
    ASSERT(joypad.Read() == 0xFF);
    ASSERT(interrupts == 1);

    // After reset, press triggers again.
    joypad.Write(0x20);
    joypad.SetButton(Button::Right, true);
    ASSERT(interrupts == 2);
}

} // namespace

int main()
{
    TestTimerInitialAndReset();
    TestTimerDivider();
    TestTimerFrequencies();
    TestTimerDisabled();
    TestTimerTacMask();
    TestTimerOverflow();
    TestTimerReloadWrites();
    TestTimerWriteDivFallingEdge();
    TestTimerWriteTacFallingEdge();
    TestTimerNoCallback();
    TestJoypadInitialAndSelection();
    TestJoypadDirectionButtons();
    TestJoypadActionButtons();
    TestJoypadUnselectedGroup();
    TestJoypadInterrupts();
    TestJoypadReset();

    std::printf("All timer and joypad tests passed.\n");
    return 0;
}
