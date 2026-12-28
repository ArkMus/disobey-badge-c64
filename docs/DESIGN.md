# Design notes

How the emulator and its badge integration work, and why. For installing and
using it, see the [README](../README.md).

## The emulator (`c64emu/`)

| File | Purpose |
|---|---|
| `c64.h`, `c64.c` | core: 6510 CPU, PLA banking, VIC-II, 2x CIA, SID register stub |
| `hle.inc` | native KERNAL/BASIC replacements (included into `c64.c`) |
| `gen_cpu.py` → `cpu_ops.inc`, `cpu_tables.inc` | **generated** CPU interpreter. Edit the generator, not the .inc files |
| `gen_font.py` → `c64_font.h` | **generated** charset from public-domain font8x8 (`font8x8_basic.h`, dhepper/font8x8) |
| `modc64emu.c` | MicroPython module `c64emu` |
| `micropython.cmake` | user C module definition |
| `host/main.c` | headless PC harness: runs a PRG with scripted input and dumps PPM frames |
| `host/cputest.c` | runs Klaus Dormann's `6502_functional_test.bin` (start `0400`, success at `3469`) |
| `host/trace.c`, `host/dump.c` | instruction trace / RAM dump after N frames |

Regenerate after changing the generators:
```sh
cd c64emu
python3 gen_cpu.py > cpu_ops.inc && python3 gen_cpu.py --tables > cpu_tables.inc
python3 gen_font.py path/to/font8x8_basic.h > c64_font.h
```

### Design decisions (and why)
- **No Commodore ROMs** (copyright). Boot is "HLE": `c64_boot_prg()` loads the PRG, sets
  up zero page, vectors, VIC and CIAs as if BASIC had run `RUN`, parses the `SYS` address
  from the BASIC stub (products like `SYS π*656` work too), and jumps there.
  Our stub KERNAL and BASIC ROMs are mostly `RTS`. Opcode `$02` (KIL) inside the stub ROMs
  is a **trap** into C (`hle_trap()`): `$EA31` IRQ keyboard scan, `GETIN`, `CHROUT` (mini
  screen editor), `$E544` clear screen, `$AB1E` STROUT, `PLOT`, `SCNKEY`. Real ROMs can be
  passed to `c64emu.init(prg, kernal, basic, chargen)`, but that path is untested.
- **VIC is line-based**: a whole raster line is rendered at line end. Bad lines steal 40
  cycles and each sprite with DMA 2 cycles. Handles raster splits per line, not mid-line.
- **RAM is four 16 KB chunks** (`c->bank[4]`), one per VIC bank, because internal SRAM
  has no free 64 KB block. `c->ram` == `bank[0]` (zero page, stack, KERNAL variables, default screen).
  Chunks go to internal SRAM if at least 48 KB stays free (`INTERNAL_RESERVE`), else PSRAM.
- **Memory access**: inline fast path for plain RAM, out-of-line `mem_read_slow` /
  `mem_write_slow` for ROM/IO and `$00/$01`. RAM `$00/$01` mirror the CPU port (`sync_port`)
  so page 0 stays on the fast path.
- **Two-level CPU dispatch** (addressing mode switch, then operation switch) keeps
  `cpu_step` around 7.5 KB of Xtensa code. The first version was 101 KB and thrashed the 16 KB I-cache.
- **`#pragma GCC optimize("O2", ...)` at the top of `c64.c` and `modc64emu.c` is essential.**
  MicroPython's ESP32 build compiles user-module sources a second time straight into
  `micropython.elf` with no `-O` flag, and those `-O0` objects are the ones linked (7x slower).
  Do not remove the pragma.
- `ESP_PLATFORM` is **not** defined for user C modules: IDF is detected with
  `__has_include("esp_heap_caps.h")` (`C64_ON_IDF`). The IRAM attribute macro `C64_HOT`
  only applies with `-DC64_USE_IRAM`. IRAM is full, so that is off.

### `c64emu` Python API
`init(prg[, kernal, basic, chargen]) -> start addr`, `set_fb(buf, w, h, mode)`
(mode 0 = scale 200→h lines, mode n>0 = crop starting at C64 line n-1),
`frame(joy, render=True) -> not jammed`, `key(col, row, down)`, `restore()`,
`peek/poke`, `deinit()`, plus diagnostics `info(n)`, `mem()`, `calib(n)`.
Joystick bits: `JOY_UP=1 DOWN=2 LEFT=4 RIGHT=8 FIRE=16`.
The framebuffer format matches the badge driver: RGB565 byte-swapped and inverted (`ST7789.rgb()`).

## Badge game screen (`c64_game.py`)
- `con_id` 64, added to `bdg/games/__init__.py` `__all__` by `tools/install.py`.
- `sync_update = True`. The loop emulates every frame and pushes every 2nd (`DRAW_EVERY`)
  with `push_display()`, one 108 KB `spi.write`: about 12 ms, versus 24 ms for `ssd.show()`.
- Paced to 20 ms per frame with `asyncio.sleep_ms`. Prints `c64: N frames, speed X%` every 500 frames.
- Controls: D-pad = joystick 2, A or stick press = fire, B = `Y` key, Start = space,
  Select tap = scaled/crop toggle, Select hold 1 s = exit.
- **Select's idle level is sampled at start** (`sel_idle`). On the badge we tested, Select idles HIGH,
  although `hardware_setup.py` says PULL_DOWN. Assuming active-high caused a grey-screen hang.
- `run()` wraps `_run()` and prints exceptions to serial, then goes back to the menu.

## Measured performance (badge, 240 MHz)
- Emulated frame: ~10.5 ms without rendering, ~13 ms with rendering. LCD push ~12 ms.
- Standalone: 100 frames in 1725 ms (real time is 2000). Inside the full firmware: 94–99% of real time.

## Changes made to the firmware (`tools/install.py`)
1. `Makefile`: the ESP32 make call gets `CMAKE_ARGS=-DUSER_C_MODULES=...`. Passing
   `USER_C_MODULES=` directly breaks the nested mpy-cross make.
2. `bdg/games/__init__.py`: adds `"c64_game"`.
3. `micropython/ports/esp32/main_esp32s3/idf_component.yml`: pins
   `espressif/tinyusb: "~0.15.0"`. Version 0.21 fails with
   `CFG_TUD_CDC_EP_BUFSIZE undeclared`.

## Build and flash notes
- If mpy-cross fails to link (`mp_qstr_frozen_const_pool`), rebuild it **without**
  `set_environ.sh` (it exports `FROZEN_MANIFEST`): `make -C micropython/mpy-cross clean all`.
- App-only flash (~20 s): `write-flash 0x10000 micropython/ports/esp32/build-ESP32_GENERIC_S3-DEVKITW2/micropython.bin`.
- Flash reads fail at 921600 baud, and at 460800 for 16 MB in one go: read 1 MB chunks.
- The console runs at **460800 baud**, and opening the port resets the badge (~9 s boot).
  Use `tools/badge/rawrun.py script.py [timeout]`; `mpremote` doesn't work out of the box.
- Only one process may hold the port: stop `tools/badge/logger.py` first (PID in `/tmp/c64_logger.pid`).
- "SHA-256 comparison failed ... booting anyway" from the bootloader is harmless.
