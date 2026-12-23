# lameboy

![CI](https://github.com/evansmal/lameboy/actions/workflows/ci.yml/badge.svg)

A Game Boy (DMG) emulator written in modern C++23.

## What works

- Complete SM83 CPU: all unprefixed and CB-prefixed opcodes, flags, interrupts,
  EI delay, DI, RETI and HALT.
- Memory bus: ROM/RAM banking via cartridge, VRAM, WRAM, echo RAM, OAM, HRAM,
  IO registers, OAM DMA, IE/IF and serial output capture.
- Cartridges: ROM-only, MBC1, MBC3 (simplified RTC) and MBC5 (battery save
  persistence is not implemented yet).
- PPU: background, window, sprites (8x8 and 8x16, flips, palettes, priority,
  10-per-line limit), LY/LYC/STAT/VBlank interrupts and mode timing.
- Timer (DIV/TIMA/TMA/TAC) and joypad.
- Headless frame runner with PPM screenshots and scheduled button presses, plus
  an interactive terminal display.

The code uses C++23 throughout: `std::expected` for fallible cartridge loading,
`std::span`/`std::ranges`, `std::format`/`std::print`, `constexpr` generated
opcode metadata, `std::rotl`/`std::rotr`, `[[nodiscard]]`/`noexcept` and cached
ANSI color sequences for the terminal renderer. The build compiles with
`-O3 -Wall -Wextra -Wpedantic`.

## Getting Started

Requires a C++23 compiler and CMake 3.20 or newer (tested with Apple Clang 21).

Start by cloning and building the project:

```sh
git clone https://github.com/evansmal/lameboy.git
cd lameboy && cmake -S . -B build && cmake --build build -j
```

## Usage

Run headless for a number of frames:

```sh
./build/lameboy roms/Tetris.gb --frames 600
```

Write the last frame as a PPM image:

```sh
./build/lameboy roms/Tetris.gb --frames 300 --dump tetris.ppm
```

Press buttons on a schedule (each press is held for 5 frames):

```sh
./build/lameboy roms/Tetris.gb --frames 650 --press 560:start --dump after_start.ppm
```

For example, navigate the Tetris title screen, options and level select into
gameplay:

```sh
./build/lameboy roms/Tetris.gb --frames 900 \
  --press 560:start --press 630:start --press 700:start --dump gameplay.ppm
```

Play in the terminal at roughly 60 fps (requires a TTY):

```sh
./build/lameboy roms/Tetris.gb --interactive
```

The interactive renderer draws the 160x144 screen at 1:1 pixel resolution using
half-block cells, so it needs a terminal of at least 160 columns by 73 rows.
Zoom out or maximize the terminal window. If the window is too small it shows a
message and resumes when the terminal is resized.

Controls: arrow keys or WASD to move, `z`/`j` for A, `x`/`k` for B, Enter for
Start, Backspace for Select, `q` or Ctrl-C to quit.

Other options: `--trace` prints decoded instructions as they execute and
`--serial` prints serial port output (useful for test ROMs).

## Tests

```sh
ctest --test-dir build --output-on-failure
```

This runs unit tests for the CPU, cartridge (ROM-only, MBC1/MBC3/MBC5), PPU and
timer/joypad, plus an integration test that boots Pokemon Blue and plays through
Tetris from the title screen into gameplay.

## Architecture

- `src/cartridge.*` - ROM header parsing, checksum and MBC1/MBC3/MBC5 banking.
- `src/cpu.*` - instruction decode/execute and interrupt handling. CPU only sees
  the `Memory` interface (`src/memory.hpp`).
- `src/bus.*` - memory map, IO registers, DMA, serial capture, forwards register
  accesses to the PPU/timer/joypad and ticks peripherals.
- `src/ppu.*` - scanline timing and rendering into a 160x144 shade framebuffer.
- `src/timer.*`, `src/joypad.*` - timer and input peripherals.
- `src/system.*` - wires CPU and bus together and runs whole frames.
- `src/terminal.*` - ANSI half-block renderer and raw keyboard input for
  `--interactive`.
- `src/decoder.*`, `src/instructions.hpp` - generated opcode metadata used by
  `--trace`.

## Generating `instructions.hpp`

We use the JSON description from [this project](https://izik1.github.io/gbops/) to code generate a header containing all of the opcodes to avoid maintaining this manually. To regenerate this header, [download the JSON source](https://raw.githubusercontent.com/izik1/gbops/master/dmgops.json) locally and run the following command:

```sh
python3 utils/generate_opcode_desc.py ops.json > src/instructions.hpp
```

## References

- [Game Boy: Complete Technical Reference]( https://gekkio.fi/files/gb-docs/gbctr.pdf )
- [Pan Docs](https://gbdev.io/pandocs)
- [gbops, an accurate opcode table for the Game Boy](https://izik1.github.io/gbops/)
