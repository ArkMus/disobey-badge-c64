/*
 * Small Commodore 64 emulator core. See c64.h.
 */
/* The MicroPython ESP32 build compiles user-module sources a second time
 * straight into the executable without any -O flag, so ask for optimisation
 * here. Jump tables are safe: this code never runs with the flash cache off. */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("O2", "jump-tables", "tree-switch-conversion")
#endif

#include <string.h>
#include "c64.h"
#include "c64_font.h"

/* On the ESP32 run the hot paths from IRAM and keep their tables in DRAM:
 * executing a large switch-based interpreter from flash thrashes the cache. */
#if defined(__has_include)
#if __has_include("esp_attr.h") && defined(C64_USE_IRAM)
#include "esp_attr.h"
#define C64_HOT IRAM_ATTR
#define C64_TABLE DRAM_ATTR
#endif
#endif
#ifndef C64_HOT
#define C64_HOT
#define C64_TABLE
#endif

/* ------------------------------------------------------------------ */
/* palette (Pepto)                                                    */
/* ------------------------------------------------------------------ */
const uint32_t c64_palette[16] = {
    0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879, 0xB8C76F,
    0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284, 0x6C5EB5, 0x959595,
};

/* ------------------------------------------------------------------ */
/* own minimal KERNAL replacement (used when no KERNAL ROM is given)   */
/* ------------------------------------------------------------------ */
static uint8_t hle_kernal[8192];

static void hle_put(uint16_t addr, const uint8_t *code, int n) {
    memcpy(&hle_kernal[addr - 0xE000], code, n);
}

static void build_hle_kernal(void) {
    memset(hle_kernal, 0x60, sizeof(hle_kernal));           /* RTS everywhere */
    /* $E000: "BASIC idle": endless loop with interrupts on */
    static const uint8_t idle[] = {0x58, 0x4C, 0x01, 0xE0};  /* CLI; JMP $E001 */
    hle_put(0xE000, idle, sizeof(idle));
    /* $FF48: IRQ/BRK entry, same layout as the real KERNAL */
    static const uint8_t irq[] = {
        0x48, 0x8A, 0x48, 0x98, 0x48,       /* PHA TXA PHA TYA PHA */
        0xBA, 0xBD, 0x04, 0x01,             /* TSX; LDA $0104,X */
        0x29, 0x10, 0xF0, 0x03,             /* AND #$10; BEQ +3 */
        0x6C, 0x16, 0x03,                   /* JMP ($0316) */
        0x6C, 0x14, 0x03,                   /* JMP ($0314) */
    };
    hle_put(0xFF48, irq, sizeof(irq));
    /* $EA31: default IRQ handler: jiffy clock, ack CIA, return */
    static const uint8_t ea31[] = {
        0x02,                                                       /* trap: scan keyboard */
        0xE6, 0xA2, 0xD0, 0x06, 0xE6, 0xA1, 0xD0, 0x02, 0xE6, 0xA0, /* INC jiffy */
        0x4C, 0x7E, 0xEA,                                           /* JMP $EA7E */
    };
    hle_put(0xEA31, ea31, sizeof(ea31));
    static const uint8_t ea7e[] = {
        0xAD, 0x0D, 0xDC,                   /* $EA7E LDA $DC0D */
        0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40, /* $EA81 PLA TAY PLA TAX PLA RTI */
    };
    hle_put(0xEA7E, ea7e, sizeof(ea7e));
    /* $FE66: BRK -> just return from interrupt */
    static const uint8_t brk[] = {0x4C, 0x81, 0xEA};
    hle_put(0xFE66, brk, sizeof(brk));
    /* $FE43: NMI entry; $FE47 default NMI handler */
    static const uint8_t nmi[] = {
        0x78, 0x6C, 0x18, 0x03,             /* SEI; JMP ($0318) */
        0x48, 0x8A, 0x48, 0x98, 0x48,       /* $FE47 PHA TXA PHA TYA PHA */
        0xAD, 0x0D, 0xDD,                   /* LDA $DD0D */
        0x4C, 0x81, 0xEA,                   /* JMP $EA81 */
    };
    hle_put(0xFE43, nmi, sizeof(nmi));
    /* $FCE2 reset: go idle */
    static const uint8_t rst[] = {0x4C, 0x00, 0xE0};
    hle_put(0xFCE2, rst, sizeof(rst));
    /* GETIN/$FFE4 and SCNKEY-ish calls: return A=0, C=0 */
    static const uint8_t getin[] = {0xA9, 0x00, 0x18, 0x60};
    hle_put(0xE100, getin, sizeof(getin));
    static const uint8_t jgetin[] = {0x4C, 0x00, 0xE1};
    hle_put(0xFFE4, jgetin, 3);   /* GETIN */
    hle_put(0xFFCF, jgetin, 3);   /* CHRIN */
    /* STOP ($FFE1): Z=0 (not pressed) */
    static const uint8_t stop[] = {0xA9, 0x01, 0x60};
    hle_put(0xE104, stop, sizeof(stop));
    static const uint8_t jstop[] = {0x4C, 0x04, 0xE1};
    hle_put(0xFFE1, jstop, 3);
    /* UDTIM ($FFEA): increment jiffy clock */
    static const uint8_t udtim[] = {0xE6, 0xA2, 0xD0, 0x06, 0xE6, 0xA1, 0xD0, 0x02, 0xE6, 0xA0, 0x60};
    hle_put(0xE110, udtim, sizeof(udtim));
    static const uint8_t judtim[] = {0x4C, 0x10, 0xE1};
    hle_put(0xFFEA, judtim, 3);
    /* vectors */
    static const uint8_t vec[] = {0x43, 0xFE, 0xE2, 0xFC, 0x48, 0xFF};
    hle_put(0xFFFA, vec, sizeof(vec));
}

/* ------------------------------------------------------------------ */
/* memory map                                                          */
/* ------------------------------------------------------------------ */
enum { M_RAM = 0, M_IO, M_KERNAL, M_BASIC, M_CHAR };

C64_HOT static void update_map(c64_t *c) {
    uint8_t bits = (c->cpu_port | ~c->cpu_ddr) & 7;
    bool loram = bits & 1, hiram = bits & 2, charen = bits & 4;
    for (int i = 0; i < 16; i++) {
        c->rmap[i] = M_RAM;
        c->wmap[i] = M_RAM;
    }
    if (loram && hiram && c->basic) {
        c->rmap[0xA] = c->rmap[0xB] = M_BASIC;
    }
    if (loram || hiram) {
        if (charen) {
            c->rmap[0xD] = c->wmap[0xD] = M_IO;
        } else {
            c->rmap[0xD] = M_CHAR;
        }
    }
    if (hiram) {
        c->rmap[0xE] = c->rmap[0xF] = M_KERNAL;
    }
}

static uint8_t io_read(c64_t *c, uint16_t a);
static void io_write(c64_t *c, uint16_t a, uint8_t v);
static void update_map(c64_t *c);

#define RAM(a) (c->bank[(uint16_t)(a) >> 14][(a) & 0x3FFF])

/* keep RAM $00/$01 mirroring what the CPU port reads back, so page 0 can use the fast path */
static void sync_port(c64_t *c) {
    c->ram[0] = c->cpu_ddr;
    c->ram[1] = (c->cpu_port & c->cpu_ddr) | (~c->cpu_ddr & 0x17);
}

/* slow paths: ROMs, IO, CPU port. Kept out of line so the interpreter stays small. */
static C64_HOT __attribute__((noinline)) uint8_t mem_read_slow(c64_t *c, uint16_t a) {
    switch (c->rmap[a >> 12]) {
        case M_IO: return io_read(c, a);
        case M_KERNAL: return c->kernal[a & 0x1FFF];
        case M_BASIC: return c->basic[a & 0x1FFF];
        case M_CHAR: return c->chargen[a & 0x0FFF];
        default: return RAM(a);
    }
}

static C64_HOT __attribute__((noinline)) void mem_write_slow(c64_t *c, uint16_t a, uint8_t v) {
    if (a < 2) {
        if (a == 0) c->cpu_ddr = v; else c->cpu_port = v;
        update_map(c);
        sync_port(c);
        return;
    }
    if (c->wmap[a >> 12] == M_IO) io_write(c, a, v);
    else RAM(a) = v;
}

static inline __attribute__((always_inline)) uint8_t mem_read(c64_t *c, uint16_t a) {
    if (__builtin_expect(c->rmap[a >> 12] == M_RAM, 1)) return RAM(a);
    return mem_read_slow(c, a);
}

static inline __attribute__((always_inline)) void mem_write(c64_t *c, uint16_t a, uint8_t v) {
    if (__builtin_expect(c->wmap[a >> 12] == M_RAM && a > 1, 1)) RAM(a) = v;
    else mem_write_slow(c, a, v);
}

uint8_t c64_peek(c64_t *c, uint16_t a) { return mem_read(c, a); }
void c64_poke(c64_t *c, uint16_t a, uint8_t v) { mem_write(c, a, v); }

/* VIC view of memory (14 bit address in the current bank) */
static inline __attribute__((always_inline)) uint8_t vic_bank(c64_t *c) {
    return 3 - ((c->cia2.pra | ~c->cia2.ddra) & 3);
}

static inline __attribute__((always_inline)) uint8_t vic_read(c64_t *c, uint16_t a14) {
    uint8_t bank = vic_bank(c);
    a14 &= 0x3FFF;
    if (!(bank & 1) && (a14 & 0x3000) == 0x1000) {
        return c->chargen[a14 & 0x0FFF];
    }
    return c->bank[bank][a14];
}

/* ------------------------------------------------------------------ */
/* CIA                                                                 */
/* ------------------------------------------------------------------ */
static void cia_reset(c64_cia_t *t) {
    memset(t, 0, sizeof(*t));
    t->ta = t->tb = 0xFFFF;
    t->ta_latch = t->tb_latch = 0xFFFF;
    t->tod[3] = 0x01;
    t->tod_stopped = true;
}

static inline __attribute__((always_inline)) void cia_update_irq(c64_cia_t *t) {
    if (t->icr_data & t->icr_mask & 0x1F) {
        t->icr_data |= 0x80;
    }
}

static inline __attribute__((always_inline)) void cia_tick(c64_cia_t *t, int n) {
    int ua = 0;
    if ((t->cra & 0x21) == 0x01) {
        t->ta -= n;
        while (t->ta < 0) {
            ua++;
            if (t->cra & 0x08) {
                t->cra &= ~1;
                t->ta = t->ta_latch;
                break;
            }
            t->ta += t->ta_latch + 1;
        }
        if (ua) t->icr_data |= 0x01;
    }
    if (t->crb & 0x01) {
        uint8_t mode = (t->crb >> 5) & 3;
        int dec = mode == 0 ? n : (mode >= 2 ? ua : 0);
        if (dec) {
            t->tb -= dec;
            if (t->tb < 0) {
                t->icr_data |= 0x02;
                if (t->crb & 0x08) {
                    t->crb &= ~1;
                    t->tb = t->tb_latch;
                } else {
                    while (t->tb < 0) t->tb += t->tb_latch + 1;
                }
            }
        }
    }
    if (ua || (t->icr_data & 2)) cia_update_irq(t);
}

static uint8_t bcd_inc(uint8_t v) {
    v++;
    if ((v & 0x0F) > 9) v = (v & 0xF0) + 0x10;
    return v;
}

static void cia_tod_tick(c64_cia_t *t) {
    if (t->tod_stopped) return;
    uint8_t div = (t->cra & 0x80) ? 5 : 6;
    if (++t->tod_div < div) return;
    t->tod_div = 0;
    t->tod[0] = bcd_inc(t->tod[0]);
    if (t->tod[0] >= 0x10) {
        t->tod[0] = 0;
        t->tod[1] = bcd_inc(t->tod[1]);
        if (t->tod[1] >= 0x60) {
            t->tod[1] = 0;
            t->tod[2] = bcd_inc(t->tod[2]);
            if (t->tod[2] >= 0x60) {
                t->tod[2] = 0;
                uint8_t pm = t->tod[3] & 0x80;
                uint8_t h = bcd_inc(t->tod[3] & 0x1F);
                if (h == 0x12) pm ^= 0x80;
                if (h == 0x13) h = 0x01;
                t->tod[3] = h | pm;
            }
        }
    }
    if (!memcmp(t->tod, t->alarm, 4)) {
        t->icr_data |= 0x04;
        cia_update_irq(t);
    }
}

C64_HOT static uint8_t cia_read(c64_t *c, c64_cia_t *t, int reg) {
    switch (reg) {
        case 0x0: {
            uint8_t v = t->pra | ~t->ddra;
            if (t == &c->cia1) {
                uint8_t pb = (t->prb | ~t->ddrb) & ~c->joy1;
                /* reverse keyboard scan */
                for (int col = 0; col < 8; col++) {
                    if (c->kbd[col] & ~pb) v &= ~(1 << col);
                }
                v &= ~c->joy2;
            } else {
                v = (t->pra & t->ddra) | (~t->ddra & 0x3F);  /* serial lines released */
            }
            return v;
        }
        case 0x1: {
            uint8_t v = t->prb | ~t->ddrb;
            if (t == &c->cia1) {
                uint8_t pa = (t->pra | ~t->ddra) & ~c->joy2;
                for (int col = 0; col < 8; col++) {
                    if (!(pa & (1 << col))) v &= ~c->kbd[col];
                }
                v &= ~c->joy1;
            }
            return v;
        }
        case 0x2: return t->ddra;
        case 0x3: return t->ddrb;
        case 0x4: return t->ta & 0xFF;
        case 0x5: return (t->ta >> 8) & 0xFF;
        case 0x6: return t->tb & 0xFF;
        case 0x7: return (t->tb >> 8) & 0xFF;
        case 0x8: {
            uint8_t v = t->tod_latched ? t->tod_latch[0] : t->tod[0];
            t->tod_latched = false;
            return v;
        }
        case 0x9: return t->tod_latched ? t->tod_latch[1] : t->tod[1];
        case 0xA: return t->tod_latched ? t->tod_latch[2] : t->tod[2];
        case 0xB:
            memcpy(t->tod_latch, t->tod, 4);
            t->tod_latched = true;
            return t->tod[3];
        case 0xC: return t->sdr;
        case 0xD: {
            uint8_t v = t->icr_data;
            t->icr_data = 0;
            return v;
        }
        case 0xE: return t->cra & ~0x10;
        default: return t->crb & ~0x10;
    }
}

C64_HOT static void cia_write(c64_t *c, c64_cia_t *t, int reg, uint8_t v) {
    switch (reg) {
        case 0x0: t->pra = v; break;
        case 0x1: t->prb = v; break;
        case 0x2: t->ddra = v; break;
        case 0x3: t->ddrb = v; break;
        case 0x4: t->ta_latch = (t->ta_latch & 0xFF00) | v; break;
        case 0x5:
            t->ta_latch = (t->ta_latch & 0x00FF) | (v << 8);
            if (!(t->cra & 1)) t->ta = t->ta_latch;
            break;
        case 0x6: t->tb_latch = (t->tb_latch & 0xFF00) | v; break;
        case 0x7:
            t->tb_latch = (t->tb_latch & 0x00FF) | (v << 8);
            if (!(t->crb & 1)) t->tb = t->tb_latch;
            break;
        case 0x8: case 0x9: case 0xA: case 0xB: {
            int i = reg - 8;
            if (i == 0) v &= 0x0F;
            else if (i < 3) v &= 0x7F;
            else v &= 0x9F;
            if (t->crb & 0x80) {
                t->alarm[i] = v;
            } else {
                if (i == 3) {
                    if ((v & 0x1F) == 0x12) v ^= 0x80;  /* hour 12 flips AM/PM on write */
                    t->tod_stopped = true;
                }
                if (i == 0) t->tod_stopped = false;
                t->tod[i] = v;
            }
            break;
        }
        case 0xC: t->sdr = v; break;
        case 0xD:
            if (v & 0x80) t->icr_mask |= v & 0x1F;
            else t->icr_mask &= ~(v & 0x1F);
            cia_update_irq(t);
            break;
        case 0xE:
            if (v & 0x10) t->ta = t->ta_latch;
            t->cra = v & ~0x10;
            break;
        default:
            if (v & 0x10) t->tb = t->tb_latch;
            t->crb = v & ~0x10;
            break;
    }
    (void)c;
}

/* ------------------------------------------------------------------ */
/* VIC registers                                                       */
/* ------------------------------------------------------------------ */
static inline __attribute__((always_inline)) bool vic_irq_out(c64_t *c) {
    return (c->vic_irq & c->vic[0x1A] & 0x0F) != 0;
}

C64_HOT static uint8_t vic_reg_read(c64_t *c, int r) {
    switch (r) {
        case 0x11: return (c->vic[0x11] & 0x7F) | ((c->raster & 0x100) >> 1);
        case 0x12: return c->raster & 0xFF;
        case 0x13: case 0x14: return 0;
        case 0x16: return c->vic[0x16] | 0xC0;
        case 0x18: return c->vic[0x18] | 0x01;
        case 0x19: return c->vic_irq | 0x70 | (vic_irq_out(c) ? 0x80 : 0);
        case 0x1A: return c->vic[0x1A] | 0xF0;
        case 0x1E: { uint8_t v = c->ss_coll; c->ss_coll = 0; return v; }
        case 0x1F: { uint8_t v = c->sb_coll; c->sb_coll = 0; return v; }
        default:
            if (r >= 0x20 && r <= 0x2E) return c->vic[r] | 0xF0;
            if (r >= 0x2F) return 0xFF;
            return c->vic[r];
    }
}

C64_HOT static void vic_reg_write(c64_t *c, int r, uint8_t v) {
    switch (r) {
        case 0x11:
            c->vic[0x11] = v;
            c->raster_cmp = (c->raster_cmp & 0xFF) | ((v & 0x80) << 1);
            if (c->raster == 0x30 && (v & 0x10)) c->den_latch = true;
            if (c->raster == c->raster_cmp) c->vic_irq |= 1;
            break;
        case 0x12:
            c->raster_cmp = (c->raster_cmp & 0x100) | v;
            if (c->raster == c->raster_cmp) c->vic_irq |= 1;
            break;
        case 0x19: c->vic_irq &= ~(v & 0x0F); break;
        case 0x1A: c->vic[0x1A] = v & 0x0F; break;
        case 0x1E: case 0x1F: break;
        default:
            if (r < 0x2F) c->vic[r] = v;
            break;
    }
}

/* ------------------------------------------------------------------ */
/* IO dispatch                                                         */
/* ------------------------------------------------------------------ */
static inline __attribute__((always_inline)) uint32_t rng_next(c64_t *c) {
    c->rng ^= c->rng << 13;
    c->rng ^= c->rng >> 17;
    c->rng ^= c->rng << 5;
    return c->rng;
}

C64_HOT static void update_nmi(c64_t *c) {
    bool line = (c->cia2.icr_data & 0x80) != 0;
    if (line && !c->nmi_line) c->nmi_pending = true;
    c->nmi_line = line;
}

C64_HOT static uint8_t io_read(c64_t *c, uint16_t a) {
    switch ((a >> 8) & 0xF) {
        case 0x0: case 0x1: case 0x2: case 0x3:
            return vic_reg_read(c, a & 0x3F);
        case 0x4: case 0x5: case 0x6: case 0x7: {
            int r = a & 0x1F;
            if (r == 0x19 || r == 0x1A) return 0xFF;
            if (r == 0x1B || r == 0x1C) return rng_next(c) & 0xFF;
            return 0;
        }
        case 0x8: case 0x9: case 0xA: case 0xB:
            return (c->cram[a & 0x3FF] & 0x0F) | (c->vic[0x21] << 4);
        case 0xC:
            return cia_read(c, &c->cia1, a & 0x0F);
        case 0xD: {
            uint8_t v = cia_read(c, &c->cia2, a & 0x0F);
            update_nmi(c);
            return v;
        }
        default:
            return 0xFF;
    }
}

C64_HOT static void io_write(c64_t *c, uint16_t a, uint8_t v) {
    switch ((a >> 8) & 0xF) {
        case 0x0: case 0x1: case 0x2: case 0x3:
            vic_reg_write(c, a & 0x3F, v);
            break;
        case 0x4: case 0x5: case 0x6: case 0x7:
            c->sid[a & 0x1F] = v;
            break;
        case 0x8: case 0x9: case 0xA: case 0xB:
            c->cram[a & 0x3FF] = v & 0x0F;
            break;
        case 0xC:
            cia_write(c, &c->cia1, a & 0x0F, v);
            break;
        case 0xD:
            cia_write(c, &c->cia2, a & 0x0F, v);
            update_nmi(c);
            break;
        default:
            break;
    }
}

/* ------------------------------------------------------------------ */
/* CPU                                                                 */
/* ------------------------------------------------------------------ */
#define FC 0x01
#define FZ 0x02
#define FI 0x04
#define FD 0x08
#define FB 0x10
#define FU 0x20
#define FV 0x40
#define FN 0x80

#define A  (c->a)
#define X  (c->x)
#define Y  (c->y)
#define SP (c->sp)
#define P  (c->p)
#define PC (c->pc)

#define RD(a)       mem_read(c, (uint16_t)(a))
#define WR(a, v)    mem_write(c, (uint16_t)(a), (uint8_t)(v))
#define FETCH()     RD(PC++)
#define FETCH16()   (PC += 2, (uint16_t)(RD(PC - 2) | (RD(PC - 1) << 8)))
#define PUSH(v)     (c->ram[0x100 | SP] = (uint8_t)(v), SP--)
#define POP()       (SP++, c->ram[0x100 | SP])
#define SETNZ(v)    (P = (P & ~(FN | FZ)) | ((v) & FN) | (((v) & 0xFF) ? 0 : FZ))
#define CMPR(r, v)  { unsigned t_ = (unsigned)(r) - (unsigned)(v); \
                      P = (P & ~(FN | FZ | FC)) | (t_ & FN) | ((t_ & 0xFF) ? 0 : FZ) | ((r) >= (v) ? FC : 0); }

static const uint8_t C64_TABLE cpu_cycles[256] = {
    7,6,2,8,3,3,5,5,3,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,4,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,3,2,2,2,3,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,4,2,2,2,5,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 2,6,2,6,4,4,4,4,2,5,2,5,5,5,5,5,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 2,5,2,5,4,4,4,4,2,4,2,4,4,4,4,4,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
};

/* NMOS decimal mode, following Bruce Clark's description
 * (http://www.6502.org/tutorials/decimal_mode.html): Z always comes from the
 * binary result; for ADC, N and V are taken before the high digit is fixed up;
 * for SBC all flags are the binary ones. */
C64_HOT static void do_adc(c64_t *c, uint8_t v) {
    int carry = P & FC;
    int bin = A + v + carry;
    int res = bin, nv = bin;
    if (P & FD) {
        int lo = (A & 15) + (v & 15) + carry;
        if (lo >= 10) lo = 16 + ((lo + 6) & 15);
        nv = res = (A & 0xF0) + (v & 0xF0) + lo;
        if (res >= 0xA0) res += 0x60;
    }
    uint8_t flags = nv & FN;
    if (!(bin & 0xFF)) flags |= FZ;
    if ((A ^ nv) & (v ^ nv) & 0x80) flags |= FV;
    if (res >= 0x100) flags |= FC;
    P = (P & ~(FN | FV | FZ | FC)) | flags;
    A = (uint8_t)res;
}

C64_HOT static void do_sbc(c64_t *c, uint8_t v) {
    int borrow = !(P & FC);
    int bin = A - v - borrow;
    int res = bin;
    if (P & FD) {
        int lo = (A & 15) - (v & 15) - borrow;
        if (lo < 0) lo = ((lo - 6) & 15) - 16;
        res = (A & 0xF0) - (v & 0xF0) + lo;
        if (res < 0) res -= 0x60;
    }
    uint8_t flags = bin & FN;
    if (!(bin & 0xFF)) flags |= FZ;
    if ((A ^ v) & (A ^ bin) & 0x80) flags |= FV;
    if (bin >= 0) flags |= FC;
    P = (P & ~(FN | FV | FZ | FC)) | flags;
    A = (uint8_t)res;
}

/* ARR (illegal): AND, then ROR with odd flags. In decimal mode each digit of
 * the AND result that is 5 or more gets a BCD fixup after the shift. */
static void do_arr(c64_t *c, uint8_t v) {
    uint8_t anded = A & v;
    uint8_t res = (anded >> 1) | ((P & FC) << 7);
    uint8_t flags = res & FN;
    if (!res) flags |= FZ;
    if ((res ^ (res << 1)) & 0x40) flags |= FV;
    if (P & FD) {
        if ((anded & 15) >= 5) res = (res & 0xF0) | ((res + 6) & 15);
        if (anded >= 0x50) { res += 0x60; flags |= FC; }
    } else if (res & 0x40) {
        flags |= FC;
    }
    P = (P & ~(FN | FV | FZ | FC)) | flags;
    A = res;
}

static inline __attribute__((always_inline)) bool irq_line(c64_t *c) {
    return vic_irq_out(c) || (c->cia1.icr_data & 0x80);
}

C64_HOT static void cpu_interrupt(c64_t *c, uint16_t vector) {
    PUSH(PC >> 8);
    PUSH(PC & 0xFF);
    PUSH((P & ~FB) | FU);
    P |= FI;
    PC = RD(vector) | (RD(vector + 1) << 8);
}

#include "cpu_tables.inc"
#include "hle.inc"

static inline __attribute__((always_inline)) bool is_hle_rom(c64_t *c, uint16_t a) {
    uint8_t m = c->rmap[a >> 12];
    return (m == M_KERNAL && c->kernal == hle_kernal) || (m == M_BASIC && c->basic == hle_basic);
}

C64_HOT static int cpu_step(c64_t *c) {
    if (c->jammed) return 2;
    if (c->nmi_pending) {
        c->nmi_pending = false;
        cpu_interrupt(c, 0xFFFA);
        return 7;
    }
    if (!(P & FI) && irq_line(c)) {
        cpu_interrupt(c, 0xFFFE);
        return 7;
    }
    uint8_t op = FETCH();
    if (op == 0x02 && is_hle_rom(c, PC - 1)) {
        hle_trap(c, hle_trap_id(PC - 1));
        return 6;
    }
    int cyc = cpu_cycles[op];
    uint16_t ea = 0;
    uint8_t v = 0;
    uint8_t cross = 0;
#include "cpu_ops.inc"
    (void)ea; (void)v;
    return cyc + (cross & cpu_penalty[op]);
}

#undef A
#undef X
#undef Y
#undef SP
#undef P
#undef PC

/* ------------------------------------------------------------------ */
/* VIC rendering                                                       */
/* ------------------------------------------------------------------ */
C64_HOT static void render_gfx(c64_t *c, uint8_t *out, uint8_t *fg) {
    uint8_t d011 = c->vic[0x11], d016 = c->vic[0x16], d018 = c->vic[0x18];
    uint8_t mode = ((d011 >> 4) & 6) | ((d016 >> 4) & 1);   /* ECM BMM MCM */
    uint8_t xs = d016 & 7;
    uint8_t bg0 = c->vic[0x21] & 15, bg1 = c->vic[0x22] & 15, bg2 = c->vic[0x23] & 15, bg3 = c->vic[0x24] & 15;
    uint16_t cbase = (d018 & 0x0E) << 10;
    uint16_t bmbase = (d018 & 0x08) << 10;
    uint8_t rc = c->rc;

    for (int i = 0; i < xs; i++) { out[i] = bg0; fg[i] = 0; }
    uint8_t *o = out + xs, *f = fg + xs;

    if (!c->display_state) {
        uint8_t d = vic_read(c, (d011 & 0x40) ? 0x39FF : 0x3FFF);
        uint8_t b = (mode & 2) ? 0 : bg0;
        if (mode == 0 || mode == 2 || mode == 4) {
            for (int ch = 0; ch < 40; ch++)
                for (int bit = 7; bit >= 0; bit--) { bool p = (d >> bit) & 1; *o++ = p ? 0 : b; *f++ = p; }
        } else {
            for (int ch = 0; ch < 40; ch++)
                for (int bit = 6; bit >= 0; bit -= 2) {
                    uint8_t pr = (d >> bit) & 3;
                    uint8_t col = pr ? 0 : b;
                    o[0] = o[1] = col; f[0] = f[1] = pr >= 2; o += 2; f += 2;
                }
        }
        return;
    }

    for (int ch = 0; ch < 40; ch++) {
        uint8_t m = c->mbuf[ch], cl = c->cbuf[ch];
        uint8_t d;
        switch (mode) {
            case 0: /* standard text */
                d = vic_read(c, cbase | (m << 3) | rc);
                for (int bit = 7; bit >= 0; bit--) { bool p = (d >> bit) & 1; *o++ = p ? cl : bg0; *f++ = p; }
                break;
            case 1: /* multicolor text */
                d = vic_read(c, cbase | (m << 3) | rc);
                if (cl & 8) {
                    uint8_t cols[4] = {bg0, bg1, bg2, cl & 7};
                    for (int bit = 6; bit >= 0; bit -= 2) {
                        uint8_t pr = (d >> bit) & 3;
                        o[0] = o[1] = cols[pr]; f[0] = f[1] = pr >= 2; o += 2; f += 2;
                    }
                } else {
                    for (int bit = 7; bit >= 0; bit--) { bool p = (d >> bit) & 1; *o++ = p ? cl : bg0; *f++ = p; }
                }
                break;
            case 2: { /* standard bitmap */
                d = vic_read(c, bmbase | (((c->vc + ch) & 0x3FF) << 3) | rc);
                uint8_t c1 = m >> 4, c0 = m & 15;
                for (int bit = 7; bit >= 0; bit--) { bool p = (d >> bit) & 1; *o++ = p ? c1 : c0; *f++ = p; }
                break;
            }
            case 3: { /* multicolor bitmap */
                d = vic_read(c, bmbase | (((c->vc + ch) & 0x3FF) << 3) | rc);
                uint8_t cols[4] = {bg0, m >> 4, m & 15, cl};
                for (int bit = 6; bit >= 0; bit -= 2) {
                    uint8_t pr = (d >> bit) & 3;
                    o[0] = o[1] = cols[pr]; f[0] = f[1] = pr >= 2; o += 2; f += 2;
                }
                break;
            }
            case 4: { /* ECM text */
                d = vic_read(c, cbase | ((m & 0x3F) << 3) | rc);
                uint8_t b = (m >> 6) == 0 ? bg0 : (m >> 6) == 1 ? bg1 : (m >> 6) == 2 ? bg2 : bg3;
                for (int bit = 7; bit >= 0; bit--) { bool p = (d >> bit) & 1; *o++ = p ? cl : b; *f++ = p; }
                break;
            }
            default: { /* invalid modes: black, but still produce foreground for collisions */
                if (mode & 2) d = vic_read(c, (bmbase | (((c->vc + ch) & 0x3FF) << 3) | rc) & 0x39FF);
                else d = vic_read(c, (cbase | ((m & 0x3F) << 3) | rc));
                if ((mode & 1) && ((mode & 2) || (cl & 8))) {
                    for (int bit = 6; bit >= 0; bit -= 2) {
                        uint8_t pr = (d >> bit) & 3;
                        o[0] = o[1] = 0; f[0] = f[1] = pr >= 2; o += 2; f += 2;
                    }
                } else {
                    for (int bit = 7; bit >= 0; bit--) { *o++ = 0; *f++ = (d >> bit) & 1; }
                }
                break;
            }
        }
    }
}

/* sprite collision scratch: indexed by sprite X coordinate */
#define SPR_XMAX 504
static uint8_t spr_occ[SPR_XMAX + 64];

C64_HOT static void do_sprites(c64_t *c, uint8_t *out, const uint8_t *fg, bool visible, bool gfx) {
    uint8_t active = 0;
    for (int s = 0; s < 8; s++) {
        if (c->spr[s].dma && (c->vic[0x15] & (1 << s))) active |= 1 << s;
    }
    if (!active) return;
    memset(spr_occ, 0, sizeof(spr_occ));
    uint8_t claimed[C64_SCREEN_W];
    if (visible) memset(claimed, 0, sizeof(claimed));
    uint16_t vm = (c->vic[0x18] & 0xF0) << 6;
    uint8_t ss = 0, sb = 0;

    for (int s = 0; s < 8; s++) {
        if (!(active & (1 << s))) continue;
        uint8_t mask = 1 << s;
        uint16_t ptr = vic_read(c, vm | 0x3F8 | s) << 6;
        uint8_t mc = c->spr[s].mc;
        uint32_t data = (vic_read(c, ptr | mc) << 16) | (vic_read(c, ptr | (mc + 1)) << 8) | vic_read(c, ptr | (mc + 2));
        if (!data) continue;
        int sx = c->vic[s * 2] | ((c->vic[0x10] & mask) ? 0x100 : 0);
        if (sx >= SPR_XMAX) sx -= SPR_XMAX;
        bool multi = c->vic[0x1C] & mask;
        int xe = (c->vic[0x1D] & mask) ? 1 : 0;
        bool behind = c->vic[0x1B] & mask;
        uint8_t scol = c->vic[0x27 + s] & 15;
        uint8_t mc0 = c->vic[0x25] & 15, mc1 = c->vic[0x26] & 15;
        int width = 24 << xe;
        for (int p = 0; p < width; p++) {
            int bi = p >> xe;
            uint8_t col;
            if (multi) {
                uint8_t pr = (data >> (22 - (bi & ~1))) & 3;
                if (!pr) continue;
                col = pr == 1 ? mc0 : pr == 2 ? scol : mc1;
            } else {
                if (!((data >> (23 - bi)) & 1)) continue;
                col = scol;
            }
            int X = sx + p;
            if (X >= SPR_XMAX) X -= SPR_XMAX;
            uint8_t occ = spr_occ[X];
            if (occ) ss |= occ | mask;
            spr_occ[X] = occ | mask;
            int dx = X - 24;
            if (dx >= 0 && dx < C64_SCREEN_W) {
                bool f = gfx && fg[dx];
                if (f) sb |= mask;
                if (visible && !claimed[dx]) {
                    claimed[dx] = 1;
                    if (!(behind && f)) out[dx] = col;
                }
            }
        }
    }
    if (ss) {
        if (!c->ss_coll) c->vic_irq |= 4;
        c->ss_coll |= ss;
    }
    if (sb) {
        if (!c->sb_coll) c->vic_irq |= 2;
        c->sb_coll |= sb;
    }
}

C64_HOT static void vic_start_line(c64_t *c) {
    uint16_t line = c->raster;
    uint8_t d011 = c->vic[0x11];
    if (line == 0) {
        c->vcbase = 0;
        c->den_latch = false;
    }
    if (line == c->raster_cmp) c->vic_irq |= 1;
    if (line == 0x30 && (d011 & 0x10)) c->den_latch = true;
    c->badline = c->den_latch && line >= 0x30 && line <= 0xF7 && (line & 7) == (d011 & 7);
    c->vc = c->vcbase;
    if (c->badline) {
        c->display_state = true;
        c->rc = 0;
        uint16_t vm = (c->vic[0x18] & 0xF0) << 6;
        for (int i = 0; i < 40; i++) {
            uint16_t o = (c->vc + i) & 0x3FF;
            c->mbuf[i] = vic_read(c, vm | o);
            c->cbuf[i] = c->cram[o] & 15;
        }
    }
    /* vertical border flip-flop */
    bool rsel = d011 & 0x08;
    if (line == (rsel ? 251 : 247)) c->vborder = true;
    if (line == (rsel ? 51 : 55) && (d011 & 0x10)) c->vborder = false;
    /* sprite DMA start */
    for (int s = 0; s < 8; s++) {
        if (!c->spr[s].dma && (c->vic[0x15] & (1 << s)) && c->vic[s * 2 + 1] == (line & 0xFF)) {
            c->spr[s].dma = true;
            c->spr[s].mc = 0;
            c->spr[s].expflip = true;
        }
    }
}

C64_HOT static void vic_end_line(c64_t *c) {
    uint16_t line = c->raster;
    bool visible = line >= C64_FIRST_LINE && line < C64_FIRST_LINE + C64_SCREEN_H;
    uint8_t fg[C64_SCREEN_W + 16];
    uint8_t *out = c->line;
    bool gfx = !c->vborder;
    if (gfx) {
        render_gfx(c, out, fg);
    } else if (visible) {
        memset(out, c->vic[0x20] & 15, C64_SCREEN_W);
    }
    do_sprites(c, out, fg, visible, gfx);
    if (visible) {
        if (gfx && !(c->vic[0x16] & 0x08)) {
            uint8_t b = c->vic[0x20] & 15;
            memset(out, b, 7);
            memset(out + C64_SCREEN_W - 9, b, 9);
        }
        if (c->line_cb) c->line_cb(c->line_ctx, line - C64_FIRST_LINE, out);
    }
    /* row counter logic (cycle 58) */
    uint16_t vc_end = c->display_state ? c->vc + 40 : c->vc;
    if (c->rc == 7) {
        c->vcbase = vc_end & 0x3FF;
        if (!c->badline) c->display_state = false;
    }
    if (c->display_state) c->rc = (c->rc + 1) & 7;
    /* sprite data counters */
    for (int s = 0; s < 8; s++) {
        c64_sprite_t *sp = &c->spr[s];
        if (!sp->dma) continue;
        if (c->vic[0x17] & (1 << s)) sp->expflip = !sp->expflip;
        else sp->expflip = true;
        if (sp->expflip) {
            sp->mc += 3;
            if (sp->mc >= 63) sp->dma = false;
        }
    }
}

/* ------------------------------------------------------------------ */
/* main loop                                                           */
/* ------------------------------------------------------------------ */
C64_HOT void c64_run_frame(c64_t *c) {
    for (uint16_t line = 0; line < C64_LINES; line++) {
        c->raster = line;
        vic_start_line(c);
        int budget = C64_CYC_LINE;
        if (c->badline) budget -= 40;
        for (int s = 0; s < 8; s++) if (c->spr[s].dma) budget -= 2;
        while (c->cyc < budget) {
            int n = cpu_step(c);
            c->cyc += n;
            cia_tick(&c->cia1, n);
            cia_tick(&c->cia2, n);
            if (c->cia2.icr_data & 0x80) update_nmi(c);
        }
        c->cyc -= budget;
        c->total_cycles += C64_CYC_LINE;
        vic_end_line(c);
    }
    cia_tod_tick(&c->cia1);
    cia_tod_tick(&c->cia2);
    c->frame++;
}

/* ------------------------------------------------------------------ */
/* setup                                                               */
/* ------------------------------------------------------------------ */
static void hw_reset(c64_t *c) {
    memset(c->vic, 0, sizeof(c->vic));
    memset(c->sid, 0, sizeof(c->sid));
    memset(c->spr, 0, sizeof(c->spr));
    memset(c->kbd, 0, sizeof(c->kbd));
    c->raster = 0;
    c->raster_cmp = 0;
    c->vic_irq = 0;
    c->vcbase = c->vc = 0;
    c->rc = 0;
    c->display_state = c->den_latch = c->badline = false;
    c->vborder = true;
    c->ss_coll = c->sb_coll = 0;
    cia_reset(&c->cia1);
    cia_reset(&c->cia2);
    c->cpu_ddr = 0x2F;
    c->cpu_port = 0x37;
    update_map(c);
    sync_port(c);
    c->nmi_line = c->nmi_pending = c->jammed = false;
    c->cyc = 0;
    c->a = c->x = c->y = 0;
    c->sp = 0xFD;
    c->p = FU | FI;
}

static void clear_ram(c64_t *c) {
    for (int i = 0; i < 4; i++) memset(c->bank[i], 0, 0x4000);
}

void c64_init(c64_t *c, uint8_t *const bank[4], const uint8_t *kernal, const uint8_t *basic, const uint8_t *chargen) {
    memset(c, 0, sizeof(*c));
    for (int i = 0; i < 4; i++) c->bank[i] = bank[i];
    c->ram = bank[0];
    clear_ram(c);
    if (!kernal) {
        build_hle_kernal();
        build_hle_traps();
        kernal = hle_kernal;
        if (!basic) basic = hle_basic;
    }
    c->kernal = kernal;
    c->basic = basic;
    c->chargen = chargen ? chargen : c64_font;
    c->rng = 0x12345678;
    hw_reset(c);
}

void c64_reset(c64_t *c) {
    hw_reset(c);
    c->pc = mem_read(c, 0xFFFC) | (mem_read(c, 0xFFFD) << 8);
}

int c64_load_prg(c64_t *c, const uint8_t *prg, uint32_t len) {
    if (len < 3) return -1;
    uint32_t addr = prg[0] | (prg[1] << 8);
    uint32_t n = len - 2;
    if (addr + n > 0x10000) n = 0x10000 - addr;
    for (uint32_t i = 0; i < n; i++) RAM(addr + i) = prg[2 + i];
    return (int)addr;
}

/* Find the SYS address in a BASIC stub. Supports "SYS 2061", "SYS(2061)" and
 * simple products like "SYS {pi}*656" which some programs use. */
static int find_sys(const uint8_t *ram, uint16_t start) {
    uint16_t p = start + 4;
    for (int i = 0; i < 80 && ram[p]; i++, p++) {
        if (ram[p] != 0x9E) continue;
        p++;
        double acc = 0;
        double term = 1;
        bool have = false;
        int op = '*';
        for (;;) {
            uint8_t ch = ram[p];
            double val;
            if (ch == ' ' || ch == '(' || ch == ')') { p++; continue; }
            if (ch == 0xFF) { val = 3.14159265; p++; }
            else if (ch >= '0' && ch <= '9') {
                val = 0;
                while (ram[p] >= '0' && ram[p] <= '9') val = val * 10 + (ram[p++] - '0');
            } else break;
            if (!have) { term = val; have = true; }
            else if (op == '*') term *= val;
            else if (op == '/') term /= val;
            ch = ram[p];
            if (ch == 0xAC) { op = '*'; p++; }          /* '*' token */
            else if (ch == 0xAD) { op = '/'; p++; }     /* '/' token */
            else if (ch == 0xAA) { acc += term; have = false; p++; } /* '+' token */
            else break;
        }
        acc += have ? term : 0;
        return (int)acc;
    }
    return -1;
}

int c64_boot_prg(c64_t *c, const uint8_t *prg, uint32_t len) {
    uint8_t *r = c->ram;
    clear_ram(c);
    memset(c->cram, 14, sizeof(c->cram));
    hw_reset(c);
    int addr = c64_load_prg(c, prg, len);
    if (addr < 0) return -1;
    uint16_t end = (uint16_t)(addr + len - 2);

    /* screen + KERNAL/BASIC variables as left behind by a normal boot + RUN */
    memset(&r[0x0400], 0x20, 1000);
    r[0x2B] = 0x01; r[0x2C] = 0x08;
    r[0x2D] = r[0x2F] = r[0x31] = end & 0xFF;
    r[0x2E] = r[0x30] = r[0x32] = end >> 8;
    r[0x33] = 0x00; r[0x34] = 0xA0; r[0x37] = 0x00; r[0x38] = 0xA0;
    r[0x0281] = 0x00; r[0x0282] = 0x08; r[0x0283] = 0x00; r[0x0284] = 0xA0;
    r[0x0288] = 0x04; r[0x0286] = 0x0E; r[0x0289] = 10;
    r[0xC5] = r[0xCB] = 0x40;
    r[0x028F] = 0x48; r[0x0290] = 0xEB;
    r[0x0314] = 0x31; r[0x0315] = 0xEA;
    r[0x0316] = 0x66; r[0x0317] = 0xFE;
    r[0x0318] = 0x47; r[0x0319] = 0xFE;
    sync_port(c);

    c->vic[0x11] = 0x1B; c->vic[0x16] = 0xC8; c->vic[0x18] = 0x15;
    c->vic[0x20] = 14; c->vic[0x21] = 6;
    c->raster_cmp = 0x137;

    c->cia1.ta_latch = 0x4025; c->cia1.ta = 0x4025; c->cia1.cra = 0x01;
    c->cia1.icr_mask = 0x01;
    c->cia1.ddra = 0xFF; c->cia1.pra = 0x7F; c->cia1.ddrb = 0x00; c->cia1.prb = 0xFF;
    c->cia1.tod_stopped = false;
    c->cia2.ddra = 0x3F; c->cia2.pra = 0x97; c->cia2.ddrb = 0x00; c->cia2.prb = 0xFF;

    int start = addr;
    if (addr == 0x0801) {
        int sys = find_sys(r, 0x0801);
        if (sys > 0 && sys < 0x10000) start = sys;
    }
    /* return address: BASIC "idle" loop in our KERNAL stub (or warm start) */
    c->sp = 0xFF;
    uint16_t ret = c->kernal == hle_kernal ? 0xE000 - 1 : 0xE37B - 1;
    r[0x1FF] = ret >> 8;
    r[0x1FE] = ret & 0xFF;
    c->sp = 0xFD;
    c->p = FU;
    c->pc = (uint16_t)start;
    return start;
}

void c64_key(c64_t *c, int col, int row, bool down) {
    if (col < 0 || col > 7 || row < 0 || row > 7) return;
    if (down) c->kbd[col] |= 1 << row;
    else c->kbd[col] &= ~(1 << row);
}

void c64_restore(c64_t *c) {
    c->nmi_pending = true;
}

/* single instruction step (used by the CPU test harness) */
int c64_step(c64_t *c) {
    return cpu_step(c);
}
