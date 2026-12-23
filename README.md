# lameboy

![CI](https://github.com/evansmal/lameboy/actions/workflows/ci.yml/badge.svg)

A Game Boy (DMG) emulator written in modern C++23.

## What works

- Complete SM83 CPU: all unprefixed and CB-prefixed opcodes, flags, interrupts,
  EI delay, DI, RETI and HALT.
- Memory bus: ROM/RAM banking via cartridge, VRAM, WRAM, echo RAM, OAM, HRAM,
  IO registers, OAM DMA, IE/IF and serial output capture. OAM DMA is
  cycle-stepped (1 M-cycle startup delay plus 160 M-cycle byte transfers),
  locks CPU OAM access while active, supports restart, and mirrors DMG DMA
  sources at 0xFE00-0xFFFF into WRAM. CPU OAM access is also blocked during
  PPU modes 2 and 3 (reads return 0xFF, writes are ignored).
- Cartridges: ROM-only, MBC1, MBC2 (with 512x4-bit nibble RAM), MBC3 (with a
  real wall-clock driven RTC) and MBC5. Battery-backed RAM and MBC3 RTC state
  persist to `.sav` files.
- Save states: complete machine snapshots (CPU, bus, PPU, timer, joypad,
  cartridge banking/RAM/RTC) with a versioned, checksummed binary format and
  ROM identity validation.
- PPU: background, window, sprites (8x8 and 8x16, flips, palettes, priority,
  10-per-line limit), LY/LYC/STAT/VBlank interrupts and mode timing. The STAT
  interrupt line is shared and edge-triggered (including STAT blocking and
  retained LY=LYC comparison across LCD off/on). Rendering is incremental
  during mode 3 so mid-scanline SCX/SCY/LCDC/palette/WX/WY changes affect
  subsequent pixels; mode 3 length is
  `172 + (SCX & 7) + 6 * selected_sprites` dots within a fixed 456-dot line.
  The DMG OAM row-corruption side effect for mode 2/3 writes is not modelled.
- Timer (DIV/TIMA/TMA/TAC) and joypad.
- Optional DMG boot ROM execution: loads a custom 256-byte boot ROM, starts in
  the pre-boot power-on state, maps it over 0x0000-0x00FF and unmaps it when
  FF50 is written.
- DMG audio APU: pulse channels 1/2 (duty cycles, envelopes, channel 1
  frequency sweep), wave channel (wave RAM, sample buffer), noise channel
  (15-bit/7-bit LFSR), frame sequencer, length timers and stereo mixer.
- Headless frame runner with PPM screenshots, WAV audio recording and
  scheduled button presses, plus an interactive terminal display.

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

Record the APU output to a 16-bit stereo 44.1 kHz PCM WAV file:

```sh
./build/lameboy roms/Tetris.gb --frames 600 --audio-out tetris.wav
```

`--audio-out` works with `--dump`, `--press`, `--trace`, `--serial` and
`--frames 0` (which still writes a valid header-only WAV). It can also be
combined with `--interactive` to record until quitting.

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

Interactive controls (defaults):

- Arrow keys or WASD: D-pad
- `z`/`j`: A; `x`/`k`: B
- Enter: Start; Backspace: Select
- `p`: pause/resume; `r`: reset (reloads the ROM and starts fresh)
- `q`: quit; Ctrl-C always exits

Holding a key keeps the Game Boy button pressed while the terminal sends
typematic repeat events; releasing it lets go after a short timeout (~220 ms).
While paused the emulator stops advancing frames but keeps polling input,
redrawing the last frame and showing `PAUSED` in the status line.

Rebind controls with `--keymap SPEC`, a comma-separated list of `action=key`
pairs. Actions are `up`, `down`, `left`, `right`, `a`, `b`, `start`, `select`,
`pause`, `reset` and `quit`. Keys are single printable characters
(case-insensitive) or the named keys `up`, `down`, `left`, `right` (arrow
keys), `enter`, `space`, `backspace`, `tab` and `escape`. For example:

```sh
./build/lameboy roms/Tetris.gb --interactive \
  --keymap "up=w,down=s,left=a,right=d,a=z,b=x,start=enter,select=backspace,quit=q"
```

Unspecified actions keep their defaults. Entries are applied left-to-right:
each entry replaces all previous keys for its action, and if a key was already
bound the later entry wins so one key never triggers two actions. Action and
named-key names are case-insensitive. Invalid specs print an error and exit
nonzero. Ctrl-C cannot be rebound and always exits.

Run with a custom DMG boot ROM (must be exactly 256 bytes):

```sh
./build/lameboy roms/Tetris.gb --boot-rom boot_dmg.bin --frames 600
```

No boot ROM is bundled with lameboy for copyright reasons. Open-source
replacement DMG boot ROMs work; without `--boot-rom` the emulator starts
directly in the standard post-boot state at PC=0x0100. While a boot ROM is
mapped, reads from FF50 return 0x00; after any write to FF50 (or when no boot
ROM is loaded) FF50 reads as 0xFF.

Other options: `--trace` prints decoded instructions as they execute and
`--serial` prints serial port output (useful for test ROMs).

## Audio

The APU emulates the four DMG channels (two pulse channels with duty cycles,
envelopes and channel 1 sweep, the wave channel, and the noise channel), the
512 Hz frame sequencer, length timers and the stereo mixer. Output is generated
at 44.1 kHz from the 4.19 MHz clock with a fractional sample accumulator.

The terminal frontend has no audio playback. Use `--audio-out FILE` to record
the APU output as a 16-bit stereo PCM WAV file and play it with an external
player. Headless runs record all APU output generated during the run;
`--audio-out` can be combined with `--dump`, `--press`, `--trace` and
`--interactive`.

### Save states

Save the machine state after running some frames:

```sh
./build/lameboy roms/Tetris.gb --frames 600 --state-out tetris.savestate
```

Resume from that state later (frames are counted from the resumed point):

```sh
./build/lameboy roms/Tetris.gb --state-in tetris.savestate --frames 60 \
  --press 10:a --dump resumed.ppm
```

`--state-in` loads before any frames run and works with `--press`, `--dump`,
`--trace`, `--serial` and `--interactive`. If the state file is missing,
corrupt, truncated, from a different format/section version, or was made for a
different ROM, the emulator prints an error and exits nonzero without changing
the current machine state. `--state-out` writes the state on exit (both headless
and interactive modes).

State files use magic bytes `LBSV`, a little-endian format version (`1`), tagged
sections with per-section versions and payload lengths, and an FNV-1a 64-bit
checksum over the whole file. The ROM section stores size, FNV-1a 64-bit ROM
hash, header checksums, cartridge type and title so a state cannot be loaded
into another ROM.

### Battery saves and RTC

For battery-backed cartridges (for example `roms/Pokemon Blue.gb`) the default
save file is `<rom_path>.sav` (e.g. `roms/Pokemon Blue.gb.sav`). It is loaded at
startup if it exists and saved on exit in both headless and interactive modes.
Use `--save-file FILE` to choose another path, or `--no-save` to disable
battery save loading/saving entirely.

```sh
./build/lameboy "roms/Pokemon Blue.gb" --frames 600
./build/lameboy "roms/Pokemon Blue.gb" --save-file /tmp/pokemon.sav --frames 600
```

Missing save files are ignored, truncated saves load the available prefix with
the remaining bytes zeroed, oversized saves ignore extra bytes, and writes are
atomic via a temporary file. MBC2's 512 nibble RAM entries are stored one per
byte with only the low nibble significant. MBC3 cartridges also write a
companion `<save_path>.rtc` file containing the RTC registers and wall-clock
anchor so time continues to pass while the emulator is not running.

The MBC3 RTC is driven by real wall-clock time (`std::chrono::system_clock` by
default): registers are binary seconds (0-59), minutes (0-59), hours (0-23),
9-bit day counter split across day-low and bit 0 of day-high, day carry in
day-high bit 7, and clock halt in day-high bit 6. The `0x00` then `0x01` latch
sequence snapshots the live registers; writes update the live registers and are
visible after the next latch. Halt freezes progress and clearing halt resumes
from the current time. Tests and tools can inject a deterministic clock with
`Cartridge::SetRtcTimeSource(std::function<std::int64_t()>)` (epoch seconds).

## Tests

```sh
ctest --test-dir build --output-on-failure
```

This runs unit tests for the CPU, cartridge (ROM-only, MBC1/MBC2/MBC3/MBC5,
wall-clock RTC), PPU, timer/joypad, bus/OAM DMA behavior, boot ROM
loading/execution, the keymap parser and the APU, plus an integration test that
boots Pokemon Blue and plays through Tetris from the title screen into
gameplay. It also runs a golden regression test that
compares FNV-1a 64-bit hashes of the 160x144 framebuffer for the Tetris title
screen, Tetris gameplay reached with Start presses, and the Pokemon Blue intro
screen against hardcoded expected values. Save-state and battery-save tests
cover round trips, validation errors, and Pokemon Blue MBC3 RAM/RTC.

External Blargg CPU conformance ROMs can be downloaded to a cache (not
committed to the repo) and run against the built emulator with:

```sh
python3 utils/run_test_roms.py --suite blargg-cpu
```

Use `--lameboy PATH`, `--cache-dir DIR` and `--filter SUBSTRING` to override the
emulator path, ROM cache directory, or subset of ROMs.

The Mooneye acceptance and emulator-only suites can be downloaded and run the
same way:

```sh
python3 utils/run_mooneye.py --lameboy build/lameboy --suite all
```

The runner selects tests applicable to a generic DMG and reads
`utils/mooneye_known_failures.txt` for the remaining known timing and hardware
gaps, so CI fails on new regressions without hiding fixed tests. Use `--strict`
to see every failure, `--suite acceptance` to narrow the run, or `--filter` to
target one area.

Sanitizer builds use the normal CMake flags, for example:

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -g" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-asan -j && ctest --test-dir build-asan --output-on-failure
```

With Clang, configure with `-DLAMEBOY_BUILD_FUZZERS=ON` to build the
`fuzz-lameboy` libFuzzer target, for example `./build/fuzz-lameboy -runs=1000`.

## Architecture

- `src/bootrom.*` - 256-byte DMG boot ROM loader and validation.
- `src/cartridge.*` - ROM header parsing, checksum, MBC1/MBC2/MBC3/MBC5
  banking, wall-clock RTC and battery save persistence.
- `src/cpu.*` - instruction decode/execute and interrupt handling. CPU only sees
  the `Memory` interface (`src/memory.hpp`).
- `src/bus.*` - memory map, IO registers, boot ROM mapping/FF50 disable, DMA,
  serial capture, forwards register accesses to the PPU/timer/joypad/APU and
  ticks peripherals.
- `src/apu.*` - DMG audio channels, frame sequencer, mixer, sample capture and
  WAV writer.
- `src/ppu.*` - scanline timing and rendering into a 160x144 shade framebuffer.
- `src/timer.*`, `src/joypad.*` - timer and input peripherals.
- `src/system.*` - wires CPU and bus together, selects pre-boot or post-boot
  start state, runs whole frames and exposes `SaveState()` / `LoadState()`.
- `src/state.*` - versioned save-state serialization/validation helpers
  (`StateWriter`/`StateReader`) and machine snapshot structures.
- `src/terminal.*` - ANSI half-block renderer and raw keyboard token polling
  for `--interactive`.
- `src/keymap.*` - configurable keymap parsing and key-to-action lookup.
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
