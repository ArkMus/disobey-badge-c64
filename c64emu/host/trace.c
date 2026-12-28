/* trace: run PRG for N frames, then print next K instructions */
#include <stdio.h>
#include <stdlib.h>
#include "../c64.h"
static uint8_t ram[65536];
int main(int argc, char **argv) {
    static c64_t c;
    FILE *f = fopen(argv[1], "rb"); static uint8_t prg[70000]; size_t n = fread(prg, 1, sizeof prg, f); fclose(f);
    c64_init(&c, (uint8_t *const[4]){ram, ram + 0x4000, ram + 0x8000, ram + 0xC000}, NULL, NULL, NULL);
    c64_boot_prg(&c, prg, n);
    int frames = atoi(argv[2]), k = atoi(argv[3]);
    for (int i = 0; i < frames; i++) c64_run_frame(&c);
    for (int i = 0; i < k; i++) {
        uint16_t pc = c.pc;
        printf("%04X  %02X %02X %02X  A=%02X X=%02X Y=%02X P=%02X SP=%02X raster=%d\n", pc, c64_peek(&c, pc), c64_peek(&c, pc+1), c64_peek(&c, pc+2), c.a, c.x, c.y, c.p, c.sp, c.raster);
        c64_step(&c);
    }
}
