import c64emu, machine
print("freq", machine.freq())
for n in (1000000, 10000000):
    us, cyc = c64emu.calib(n)
    print(n, "iters:", us, "us", cyc, "cycles", "-> %.2f cycles/iter, %.1f MHz" % (cyc / n, cyc / us))
