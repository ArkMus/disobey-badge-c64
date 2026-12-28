# C64 emulator for the Disobey 2025/2026 badge
*NOTE: Initial version of the project completely vibecoded, since me and my friends wanted to play Uuno on our badge XD*

<img src="promo_img.jpg" width="320" alt="The Disobey badge running a Commodore 64 game in the emulator">

*The emulator running on the badge. The game shown is not included.*

A small Commodore 64 emulator written for the Disobey badge (ESP32-S3,
320x170 ST7789). It builds into the badge's MicroPython firmware as a native
module and adds a "C64" entry to the Solo games menu. The core is portable C and
also runs headless on a PC.

**No games, Commodore ROMs or badge firmware are included.** You supply your own
program as a PRG file, see [Adding your game](#adding-your-game).

Developed and tested with *Uuno Turhapuro muuttaa maalle* (Amersoft, 1986),
which runs on the badge from its intro through gameplay. Other programs are
largely untested. The game is not included, and this project is not affiliated
with its rights holders.

## Features

* 6502/6510: all opcodes including the illegal ones, NMOS decimal mode.
* VIC-II, line based: text, multicolor, ECM and bitmap modes, bad lines, raster
  IRQ, borders, sprites (multicolor, expansion, priority, collisions).
* CIA 1/2: timers, TOD, interrupts, keyboard and joystick matrix, VIC bank select.
* No Commodore ROMs needed: a small KERNAL/BASIC stand-in implements the few
  routines many programs call (screen output, keyboard, GETIN, ...), and the
  font is generated from font8x8. Programs that rely on more of the ROMs won't run.
* No sound (the badge has no speaker).
* An earlier build measured 94-99% of real C64 speed inside the full firmware,
  drawing every second frame.

## Layout

| Path | What |
|---|---|
| `c64emu/` | emulator core (`c64.c`), MicroPython binding (`modc64emu.c`), code generators, PC test tools (`host/`) |
| `badge/c64_game.py` | badge game screen |
| `docs/DESIGN.md` | design notes, Python API, build and flashing gotchas |
| `tools/install.py` | adds the emulator to a firmware checkout |
| `tools/` | T64 extractor, PRG to Python converter, disassembler, image helpers |
| `tools/badge/` | serial helpers and benchmarks for the badge |

## Adding your game

The game is built into the firmware, so there is no file to copy onto the badge
itself. You need one C64 program as a `.prg` file:

1. **Get a PRG.** If you have a T64 tape image, extract it first:
   ```sh
   mkdir -p build
   python3 tools/t64extract.py my_game.t64 build    # -> build/<name>.prg
   ```
2. **Put it anywhere on your PC**, for example in `build/`. Git ignores that
   folder and all `.prg` files.
3. **Pass its path to the installer** (next section). It converts the file to
   `frozen_firmware/modules/bdg/games/c64_prg.py` inside the firmware checkout,
   which is where the C64 screen loads it from.

The badge holds one program at a time. To change it, run the installer again
with another PRG, then rebuild and flash. Without a PRG the firmware still
builds, but the "C64" menu entry just returns to the menu.

The program must fit in a single PRG: games that load more parts from tape or
disk won't work. You can try a PRG on your PC first, see
[Testing on a PC](#testing-on-a-pc).

## Installing

Get the [badge firmware](https://github.com/disobeyfi/disobey-badge-2025-game-firmware)
with its submodules and set up its build as its documentation describes
(tested against v1.1.0). Then, from this repo:

```sh
python3 tools/install.py path/to/firmware build/my_game.prg
cd path/to/firmware
make build_firmware        # -> dist/firmware_normal.bin
```

Back up your badge's flash before the first flash, then:

```sh
esptool --chip esp32s3 -p /dev/ttyUSB0 -b 460800 write-flash 0x0 dist/firmware_normal.bin
```

After flashing, start it from the badge menu: Solo games, then "C64".

The firmware you build contains your program. Don't share the image or the
generated `c64_prg.py` unless you may distribute that program.

## Controls

| Badge | C64 |
|---|---|
| D-pad | joystick port 2 |
| A / stick press | fire |
| B | `Y` key |
| Start | space |
| Select tap | toggle scaled whole screen / 1:1 cropped view |
| Select hold 1 s | back to the badge menu |

## Testing on a PC

```sh
mkdir -p build/out
gcc -O2 -Wall -o build/c64host c64emu/host/main.c c64emu/c64.c
build/c64host build/my_game.prg 1000 build/out "200:F:5,400:R:50" 100
python3 tools/ppm2png.py build/out/*.ppm
```

The input script is `frame:keys:duration`; see `c64emu/host/main.c` for the keys.
`c64emu/host/cputest.c` runs Klaus Dormann's
[6502 functional test](https://github.com/Klaus2m5/6502_65C02_functional_tests)
(not included).

## Licence and credits

MIT, see [LICENSE](LICENSE).

* Font: generated from [font8x8](https://github.com/dhepper/font8x8) by Daniel
  Hepper (public domain).
* Colours: Philip "Pepto" Timmermann's C64 palette values.
* Decimal mode: based on Bruce Clark's [description](http://www.6502.org/tutorials/decimal_mode.html).

This is an unofficial hobby project, not affiliated with Disobey or with the
owners of the Commodore trademarks. It was written with the help of Claude.
