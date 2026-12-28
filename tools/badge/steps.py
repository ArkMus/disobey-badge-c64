import sys
try:
    import gc, time, c64emu
    print("1 import hw"); import hardware_setup
    from hardware_setup import BtnConfig
    from gui.core.ugui import Screen, ssd
    print("2 import game"); import bdg.games.c64_game as g
    print("3 prg"); from bdg.games.c64_prg import PRG; print(len(PRG))
    gc.collect(); print("4 init", c64emu.init(PRG))
    print("5 set_fb"); c64emu.set_fb(ssd.mvb, ssd.width, ssd.height, 0)
    b = BtnConfig
    print("6 pins", b.btn_select.value(), b.btn_a.value())
    for i in range(3): c64emu.frame(0, True); g.push_display()
    print("7 ok")
    c64emu.deinit()
except Exception as e:
    sys.print_exception(e)
