/*
 * Small Commodore 64 emulator core, written for the Disobey 2025 badge
 * (ESP32-S3 + 320x170 ST7789), but portable C99.
 *
 * Emulated: 6502/6510 incl. illegal opcodes and NMOS decimal mode,
 * PLA banking, VIC-II (line based: all text/bitmap modes, sprites incl.
 * collisions and priorities, raster IRQ, bad lines, borders), both CIAs
 * (timers, TOD, ICR, keyboard/joystick matrix). SID registers are stored
 * but no audio is generated (the badge has no speaker).
 *
 * ROMs are optional. Without them a tiny self-written KERNAL replacement
 * and font are used and PRG files are started directly ("HLE boot").
 */
#ifndef C64_H
#define C64_H

#include <stdint.h>
#include <stdbool.h>

#define C64_LINES       312   /* PAL */
#define C64_CYC_LINE    63
#define C64_SCREEN_W    320
#define C64_SCREEN_H    200
#define C64_FIRST_LINE  51    /* first raster line of the 25-row window */

/* joystick bits (active high in this API) */
#define C64_JOY_UP      0x01
#define C64_JOY_DOWN    0x02
#define C64_JOY_LEFT    0x04
#define C64_JOY_RIGHT   0x08
#define C64_JOY_FIRE    0x10

typedef struct {
    int32_t ta, tb;
    uint16_t ta_latch, tb_latch;
    uint8_t cra, crb;
    uint8_t icr_mask, icr_data;
    uint8_t pra, prb, ddra, ddrb;
    uint8_t sdr;
    /* TOD: 0=10ths 1=sec 2=min 3=hr (BCD) */
    uint8_t tod[4], tod_latch[4], alarm[4];
    bool tod_latched, tod_stopped;
    uint8_t tod_div;
} c64_cia_t;

typedef struct {
    bool dma;
    uint8_t mc;      /* data counter, 0..63 */
    bool expflip;    /* y expansion flip-flop */
} c64_sprite_t;

typedef void (*c64_line_cb)(void *ctx, int line, const uint8_t *pixels /* 320 color indices */);

typedef struct c64 {
    /* memory */
    uint8_t *bank[4];          /* 64K RAM as four 16K chunks (= VIC banks) */
    uint8_t *ram;              /* == bank[0]: zero page, stack, KERNAL vars, screen */
    uint8_t cram[1024];        /* color RAM (low nibble) */
    const uint8_t *basic;      /* 8K or NULL */
    const uint8_t *kernal;     /* 8K (own stub if no ROM given) */
    const uint8_t *chargen;    /* 4K (own font if no ROM given) */
    uint8_t rmap[16];          /* read map per 4K page */
    uint8_t wmap[16];          /* write map per 4K page */
    uint8_t cpu_ddr, cpu_port;

    /* cpu */
    uint16_t pc;
    uint8_t a, x, y, sp, p;
    bool nmi_line, nmi_pending, jammed;
    int32_t cyc;               /* cycles into current line (can be negative = credit) */
    uint32_t total_cycles;

    /* vic */
    uint8_t vic[0x40];
    uint16_t raster;
    uint16_t raster_cmp;
    uint8_t vic_irq;           /* $D019 latch (bits 0-3) */
    uint16_t vcbase, vc;
    uint8_t rc;
    bool display_state, den_latch, vborder, badline;
    uint8_t mbuf[40], cbuf[40];   /* fetched video matrix + color line */
    uint8_t ss_coll, sb_coll;     /* $D01E, $D01F */
    c64_sprite_t spr[8];

    /* sid (registers only) */
    uint8_t sid[0x20];
    uint32_t rng;

    c64_cia_t cia1, cia2;

    /* input */
    uint8_t kbd[8];            /* kbd[col] = bitmask of pressed rows */
    uint8_t joy1, joy2;        /* active-high C64_JOY_* bits */

    /* video output */
    uint8_t line[C64_SCREEN_W + 16];
    c64_line_cb line_cb;
    void *line_ctx;

    uint32_t frame;
} c64_t;

/* bank[i] must each point to 16384 bytes (they need not be contiguous).
 * kernal/basic/chargen may be NULL. */
void c64_init(c64_t *c, uint8_t *const bank[4], const uint8_t *kernal, const uint8_t *basic, const uint8_t *chargen);
void c64_reset(c64_t *c);           /* real reset through KERNAL ($FFFC) */
/* Load PRG (with 2-byte header). Returns load address or -1. */
int c64_load_prg(c64_t *c, const uint8_t *prg, uint32_t len);
/* HLE boot: set up machine as if BASIC had just run the PRG. */
int c64_boot_prg(c64_t *c, const uint8_t *prg, uint32_t len);
/* Run a full PAL frame (312 lines). */
void c64_run_frame(c64_t *c);
/* Keyboard: row/col in the C64 matrix. */
void c64_key(c64_t *c, int col, int row, bool down);
void c64_restore(c64_t *c);         /* RESTORE key -> NMI */

int c64_step(c64_t *c);
uint8_t c64_peek(c64_t *c, uint16_t addr);
void c64_poke(c64_t *c, uint16_t addr, uint8_t v);

/* Pepto palette, 0xRRGGBB */
extern const uint32_t c64_palette[16];

#endif
