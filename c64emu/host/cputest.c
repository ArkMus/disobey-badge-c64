/* Runs Klaus Dormann's 6502_functional_test.bin: cputest file.bin start success_pc */
#include <stdio.h>
#include <stdlib.h>
#include "../c64.h"
static uint8_t ram[65536];
int main(int argc, char **argv) {
    static c64_t c;
    c64_init(&c, (uint8_t *const[4]){ram, ram + 0x4000, ram + 0x8000, ram + 0xC000}, NULL, NULL, NULL);
    FILE *f = fopen(argv[1], "rb");
    size_t n = fread(ram, 1, 65536, f); fclose(f);
    (void)n;
    c.cpu_ddr = 0x07; c64_poke(&c, 1, 0x00);   /* all RAM */
    c64_poke(&c, 0, 0x07);
    ram[0] = 0; ram[1] = 0;
    c.pc = strtol(argv[2], 0, 16);
    unsigned ok = strtol(argv[3], 0, 16);
    unsigned long steps = 0;
    for (;;) {
        uint16_t pc = c.pc;
        c64_step(&c);
        steps++;
        if (c.pc == pc) break;
    }
    printf("%s at $%04X after %lu instr\n", c.pc == ok ? "PASS" : "FAIL/TRAP", c.pc, steps);
    return c.pc != ok;
}
