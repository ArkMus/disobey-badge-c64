"""
Commodore 64 emulator screen. Runs the PRG in bdg/games/c64_prg.py, which you
generate from your own program file (see README.md); none is included.

The emulator itself is the native `c64emu` module (C user module built into the
firmware). This screen feeds it the badge buttons as joystick port 2 and pushes
the rendered frames to the display.

Controls
    D-pad            joystick
    A / stick press  fire
    B                'Y' key
    Start            space
    Select (tap)     toggle scaled (whole screen) / 1:1 cropped view
    Select (hold 1s) quit back to the badge menu
"""
import asyncio
import gc
import time

import c64emu
import hardware_setup
from hardware_setup import BtnConfig
from gui.core.ugui import Screen, ssd
from gui.core.writer import CWriter
from gui.fonts import font10
from gui.core.colors import BLACK, WHITE
from bdg.widgets.hidden_active_widget import HiddenActiveWidget

FRAME_US = 20_000      # PAL frame
DRAW_EVERY = 2         # push every 2nd frame to the LCD (25 fps), emulate all 50
                       # (badge: ~10.5 ms emulation + ~3 ms render + ~12 ms LCD push)

# C64 keyboard matrix positions (column = CIA1 port A bit, row = port B bit)
KEY_Y = (3, 1)
KEY_SPACE = (7, 4)


def push_display():
    """Send the whole framebuffer in one SPI transfer (~12 ms vs ~24 ms for ssd.show())."""
    ssd._dc(0)
    ssd._cs(0)
    ssd._spi.write(b"\x2c")   # RAMWR
    ssd._dc(1)
    ssd._spi.write(ssd.mvb)
    ssd._cs(1)


class C64Screen(Screen):
    sync_update = True     # we drive the display refresh ourselves

    def __init__(self, *args, **kwargs):
        super().__init__()
        HiddenActiveWidget(CWriter(ssd, font10, WHITE, BLACK, verbose=False))
        self.running = False
        self.mode = 0          # 0 = scaled, otherwise crop offset + 1
        self.keys = {}

    def after_open(self):
        self.reg_task(self.run(), True)

    def on_hide(self):
        self.running = False
        c64emu.deinit()
        gc.collect()

    def _set_key(self, name, pos, down):
        if self.keys.get(name) != down:
            self.keys[name] = down
            c64emu.key(pos[0], pos[1], down)

    async def run(self):
        try:
            await self._run()
        except Exception as e:     # make failures visible on the serial console
            import sys
            sys.print_exception(e)
            self.running = False
            c64emu.deinit()
        # Screen.back() cancels this screen's tasks, and a task can't cancel
        # itself, so leave from a separate one.
        asyncio.create_task(self._leave())

    async def _leave(self):
        await asyncio.sleep_ms(0)          # let run() finish first
        if Screen.current_screen is self:  # not already left some other way
            Screen.back()

    async def _run(self):
        from bdg.games.c64_prg import PRG

        ssd.fill(0)
        gc.collect()
        c64emu.init(PRG)
        c64emu.set_fb(ssd.mvb, ssd.width, ssd.height, self.mode)
        b = BtnConfig
        # Select's idle level differs between badge revisions (docs say pull-down,
        # real badges idle high), so treat "pressed" as "differs from the level at start".
        sel_idle = b.btn_select.value()
        self.running = True
        n = 0
        sel_down_since = None
        next_t = time.ticks_us()
        stat_t = time.ticks_ms()
        while self.running:
            joy = 0
            if not b.btn_u.value():
                joy |= c64emu.JOY_UP
            if not b.btn_d.value():
                joy |= c64emu.JOY_DOWN
            if not b.btn_l.value():
                joy |= c64emu.JOY_LEFT
            if not b.btn_r.value():
                joy |= c64emu.JOY_RIGHT
            if not b.btn_a.value() or not b.btn_stick.value():
                joy |= c64emu.JOY_FIRE
            self._set_key("y", KEY_Y, not b.btn_b.value())
            self._set_key("space", KEY_SPACE, not b.btn_start.value())

            if b.btn_select.value() != sel_idle:
                if sel_down_since is None:
                    sel_down_since = time.ticks_ms()
                elif time.ticks_diff(time.ticks_ms(), sel_down_since) > 1000:
                    break
            elif sel_down_since is not None:
                sel_down_since = None
                self.mode = 16 if self.mode == 0 else 0   # crop keeps the play field
                c64emu.set_fb(ssd.mvb, ssd.width, ssd.height, self.mode)

            draw = (n % DRAW_EVERY) == 0
            c64emu.frame(joy, draw)
            if draw:
                push_display()
            n += 1
            if n % 500 == 0:   # status on the serial console every 10 s of C64 time
                now = time.ticks_ms()
                print("c64: %d frames, speed %d%%" % (n, 1000000 // max(1, time.ticks_diff(now, stat_t))))
                stat_t = now

            # keep real-time pace; never sleep "negative", drop the backlog if late
            next_t = time.ticks_add(next_t, FRAME_US)
            wait = time.ticks_diff(next_t, time.ticks_us())
            if wait > 0:
                await asyncio.sleep_ms(wait // 1000)
            else:
                if wait < -100_000:
                    next_t = time.ticks_us()
                await asyncio.sleep_ms(0)

        self.running = False
        c64emu.deinit()
        gc.collect()
        # wait for Select release so it doesn't trigger anything on the menu
        while b.btn_select.value() != sel_idle:
            await asyncio.sleep_ms(20)


def badge_game_config():
    return {
        "con_id": 64,
        "title": "C64",
        "screen_class": C64Screen,
        "screen_args": (),
        "multiplayer": False,
        "description": "Commodore 64 emulator",
    }
