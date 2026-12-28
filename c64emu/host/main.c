/*
 * Desktop test harness: run a PRG headless, apply scripted input, dump PPM frames.
 *
 *   c64host game.prg frames outdir [script] [dump_every]
 *
 * script: comma separated "frame:keys:duration", keys from
 *   U D L R F (joystick 2), S (space), E (return), Y, N, 1 (F1), 3 (F3), 5 (F5), 7 (F7), T (key 2)
 * e.g. "200:F:5,400:R:50"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../c64.h"

static uint8_t fb[C64_SCREEN_H][C64_SCREEN_W];
static uint8_t ram[65536];
static c64_t c64;

static void line_cb(void *ctx, int line, const uint8_t *px) {
    (void)ctx;
    memcpy(fb[line], px, C64_SCREEN_W);
}

static void dump(const char *dir, int frame) {
    char fn[512];
    snprintf(fn, sizeof(fn), "%s/f%05d.ppm", dir, frame);
    FILE *f = fopen(fn, "wb");
    fprintf(f, "P6 %d %d 255\n", C64_SCREEN_W, C64_SCREEN_H);
    for (int y = 0; y < C64_SCREEN_H; y++)
        for (int x = 0; x < C64_SCREEN_W; x++) {
            uint32_t c = c64_palette[fb[y][x] & 15];
            fputc(c >> 16, f); fputc((c >> 8) & 255, f); fputc(c & 255, f);
        }
    fclose(f);
}

static uint8_t *load_file(const char *path, long *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); *len = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*len);
    if (fread(b, 1, *len, f) != (size_t)*len) exit(1);
    fclose(f);
    return b;
}

typedef struct { int frame, dur; char keys[16]; } ev_t;

static void apply_keys(const char *k, bool down) {
    for (; *k; k++) {
        uint8_t j = 0;
        switch (*k) {
            case 'U': j = C64_JOY_UP; break; case 'D': j = C64_JOY_DOWN; break;
            case 'L': j = C64_JOY_LEFT; break; case 'R': j = C64_JOY_RIGHT; break;
            case 'F': j = C64_JOY_FIRE; break;
            case 'S': c64_key(&c64, 7, 4, down); break;
            case 'E': c64_key(&c64, 0, 1, down); break;
            case 'N': c64_key(&c64, 4, 7, down); break;
            case '1': c64_key(&c64, 0, 4, down); break;
            case '3': c64_key(&c64, 0, 5, down); break;
            case '5': c64_key(&c64, 0, 6, down); break;
            case '7': c64_key(&c64, 0, 3, down); break;
            case 'Y': c64_key(&c64, 3, 1, down); break;
            case 'T': c64_key(&c64, 7, 3, down); break;
        }
        if (j) { if (down) c64.joy2 |= j; else c64.joy2 &= ~j; }
    }
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s prg frames outdir [script] [every]\n", argv[0]); return 1; }
    long len;
    uint8_t *prg = load_file(argv[1], &len);
    int frames = atoi(argv[2]);
    const char *out = argv[3];
    ev_t ev[64]; int nev = 0;
    if (argc > 4 && argv[4][0]) {
        char *s = strdup(argv[4]);
        for (char *t = strtok(s, ","); t && nev < 64; t = strtok(NULL, ",")) {
            sscanf(t, "%d:%15[^:]:%d", &ev[nev].frame, ev[nev].keys, &ev[nev].dur);
            nev++;
        }
    }
    int every = argc > 5 ? atoi(argv[5]) : 50;

    c64_init(&c64, (uint8_t *const[4]){ram, ram + 0x4000, ram + 0x8000, ram + 0xC000}, NULL, NULL, NULL);
    c64.line_cb = line_cb;
    int start = c64_boot_prg(&c64, prg, len);
    printf("start $%04X\n", start);
    for (int f = 0; f < frames; f++) {
        for (int i = 0; i < nev; i++) {
            if (f == ev[i].frame) apply_keys(ev[i].keys, true);
            if (f == ev[i].frame + ev[i].dur) apply_keys(ev[i].keys, false);
        }
        c64_run_frame(&c64);
        if (f % every == every - 1) dump(out, f + 1);
        if (c64.jammed) { printf("CPU jammed at $%04X frame %d\n", c64.pc, f); break; }
    }
    printf("end pc=$%04X port=$%02X d011=%02X d018=%02X d016=%02X dd00=%02X irqvec=%02X%02X\n", c64.pc, c64.cpu_port,
           c64.vic[0x11], c64.vic[0x18], c64.vic[0x16], c64.cia2.pra, ram[0x315], ram[0x314]);
    return 0;
}
