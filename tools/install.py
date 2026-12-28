#!/usr/bin/env python3
"""Add the C64 emulator to a checkout of the Disobey badge firmware.

    install.py path/to/disobey-badge-2025-game-firmware [program.prg]

Copies c64emu/ and the game screen, and makes three one-line edits. Safe to run
again. The optional PRG is converted to a frozen module in the firmware tree;
use a program you have the right to use, and don't publish the result unless
you may distribute that program.
"""
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CMAKE_ARG = "CMAKE_ARGS=-DUSER_C_MODULES=$(CURDIR)/c64emu/micropython.cmake"


def edit(path, marker, pattern, repl):
    text = path.read_text()
    if marker in text:
        print(f"already done: {path}")
        return
    text, n = re.subn(pattern, lambda m: m.expand(repl), text, count=1, flags=re.S | re.M)
    if n != 1:
        sys.exit(f"{path}: expected text not found, the firmware version may differ")
    path.write_text(text)
    print(f"edited: {path}")


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    fw = Path(sys.argv[1]).resolve()
    games = fw / "frozen_firmware/modules/bdg/games"
    tinyusb = fw / "micropython/ports/esp32/main_esp32s3/idf_component.yml"
    for p in (fw / "Makefile", games / "__init__.py", tinyusb):
        if not p.is_file():
            sys.exit(f"{p} not found (is this the firmware repo, with submodules checked out?)")

    # build the emulator as a MicroPython user C module
    edit(fw / "Makefile", CMAKE_ARG,
         r"(\$\{MAKEOPTS\} -C ports/esp32)(?= && \\$)", r"\1 " + CMAKE_ARG)
    # list the screen in the games menu
    edit(games / "__init__.py", '"c64_game"',
         r"(^__all__ = \[.*?)(^\])", r'\1    "c64_game",' + "\n" + r"\2")
    # newer tinyusb versions don't build with esp_tinyusb 1.0
    edit(tinyusb, "espressif/tinyusb:",
         r'(^  espressif/esp_tinyusb: [^\n]*\n)', r'\1  espressif/tinyusb: "~0.15.0"' + "\n")

    shutil.copytree(ROOT / "c64emu", fw / "c64emu", dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns("__pycache__"))
    shutil.copy(ROOT / "badge/c64_game.py", games)
    print("copied: c64emu/, c64_game.py")
    prg = games / "c64_prg.py"
    if len(sys.argv) == 3:
        subprocess.run([sys.executable, ROOT / "tools/prg2py.py", sys.argv[2], prg], check=True)
        print(f"generated: {prg}")
    elif not prg.exists():
        print("note: no PRG installed; the C64 menu entry needs one")


if __name__ == "__main__":
    main()
