import time, gc, c64emu, ubinascii
from hardware_setup import ssd
from bdg.games.c64_prg import PRG
gc.collect()
c64emu.init(PRG)
c64emu.set_fb(ssd.mvb, 320, 170, 0)
for i in range(1300):
    c64emu.frame(0, False)
t = time.ticks_us(); c64emu.frame(0, True); t1 = time.ticks_us(); ssd.show(); t2 = time.ticks_us()
print("frame+render", time.ticks_diff(t1, t), "us  show", time.ticks_diff(t2, t1), "us")
# real-time loop like the game screen: 100 frames, draw every 2nd
t = time.ticks_us()
for n in range(100):
    c64emu.frame(0, n % 2 == 0)
    if n % 2 == 0: ssd.show()
print("100 frames (50 shown):", time.ticks_diff(time.ticks_us(), t) // 1000, "ms (realtime = 2000 ms)")
mv = ssd.mvb
print("FB_BEGIN")
for i in range(0, len(mv), 640):
    print(ubinascii.hexlify(mv[i:i+640]).decode())
print("FB_END")
c64emu.deinit()
