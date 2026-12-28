/* dump: run N frames then write RAM to file */
#include <stdio.h>
#include <stdlib.h>
#include "../c64.h"
static uint8_t ram[65536];
int main(int argc, char **argv) {
    static c64_t c; static uint8_t prg[70000];
    FILE *f = fopen(argv[1], "rb"); size_t n = fread(prg, 1, sizeof prg, f); fclose(f);
    c64_init(&c, (uint8_t *const[4]){ram, ram + 0x4000, ram + 0x8000, ram + 0xC000}, NULL, NULL, NULL); c64_boot_prg(&c, prg, n);
    for (int i = 0, fr = atoi(argv[2]); i < fr && !c.jammed; i++) c64_run_frame(&c);
    f = fopen(argv[3], "wb"); fwrite(ram, 1, 65536, f); fclose(f);
}
