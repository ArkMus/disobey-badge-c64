import time, gc, machine, c64emu
from bdg.games.c64_prg import PRG
print("freq", machine.freq())
c64emu.init(PRG)
fb = bytearray(320*170*2); c64emu.set_fb(fb, 320, 170, 0)
for i in range(1500): c64emu.frame(0, False)     # get past loading/unpacking
ram, emu, tcpu, tframe = c64emu.info(10000)
print("internal-chunks %x emu %08x  10000 steps: %d us  frame: %d us" % (ram, emu, tcpu, tframe))
t = time.ticks_us(); n = 0
while time.ticks_diff(time.ticks_us(), t) < 100000: n += 1
print("python loop iters/100ms", n)
c64emu.deinit()
c64emu.init(PRG); c64emu.set_fb(fb, 320, 170, 0)
for render in (False, True):
    t = time.ticks_us()
    for i in range(100): c64emu.frame(0, render)
    print("render" if render else "norender", time.ticks_diff(time.ticks_us(), t) // 100, "us/frame")
c64emu.deinit()
import esp32
print([h[3] for h in esp32.idf_heap_info(esp32.HEAP_DATA)])
