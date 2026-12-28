import time, gc, c64emu
from hardware_setup import ssd
from bdg.games.c64_prg import PRG
def push():
    ssd._dc(0); ssd._cs(0); ssd._spi.write(b"\x2c"); ssd._dc(1)
    ssd._spi.write(ssd.mvb)
    ssd._cs(1)
c64emu.init(PRG); c64emu.set_fb(ssd.mvb, 320, 170, 0)
for i in range(1300): c64emu.frame(0, False)
c64emu.frame(0, True)
t = time.ticks_us(); push(); print("push", time.ticks_diff(time.ticks_us(), t), "us")
for every in (1, 2):
    t = time.ticks_us()
    for n in range(100):
        d = n % every == 0
        c64emu.frame(0, d)
        if d: push()
    print("draw every", every, ":", time.ticks_diff(time.ticks_us(), t) // 1000, "ms per 100 frames (realtime 2000)")
c64emu.deinit()
