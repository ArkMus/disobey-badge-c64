/*
 * Native ("high level") implementations of the few KERNAL/BASIC routines
 * that games commonly call: screen output, keyboard scan, GETIN.
 * Included into c64.c. A trap is the byte $02 inside our own stub ROMs;
 * after the native code runs, execution continues at the next byte.
 */

static uint8_t hle_basic[8192];

/* KERNAL keycode (column*8 + row) -> PETSCII, unshifted / shifted */
static const uint8_t key_petscii[2][64] = {
    {0x14, 0x0D, 0x1D, 0x88, 0x85, 0x86, 0x87, 0x11, '3', 'W', 'A', '4', 'Z', 'S', 'E', 0,
     '5', 'R', 'D', '6', 'C', 'F', 'T', 'X', '7', 'Y', 'G', '8', 'B', 'H', 'U', 'V',
     '9', 'I', 'J', '0', 'M', 'K', 'O', 'N', '+', 'P', 'L', '-', '.', ':', '@', ',',
     0x5C, '*', ';', 0x13, 0, '=', 0x5E, '/', '1', 0x5F, 0, '2', ' ', 0, 'Q', 0x03},
    {0x94, 0x8D, 0x9D, 0x8C, 0x89, 0x8A, 0x8B, 0x91, '#', 0xD7, 0xC1, '$', 0xDA, 0xD3, 0xC5, 0,
     '%', 0xD2, 0xC4, '&', 0xC3, 0xC6, 0xD4, 0xD8, '\'', 0xD9, 0xC7, '(', 0xC2, 0xC8, 0xD5, 0xD6,
     ')', 0xC9, 0xCA, '0', 0xCD, 0xCB, 0xCF, 0xCE, 0xDB, 0xD0, 0xCC, 0xDD, '>', '[', 0xBA, '<',
     0xA9, 0xC0, ']', 0x93, 0, '=', 0xDE, '?', '!', 0x5F, 0, '"', 0xA0, 0, 0xD1, 0x83},
};

static void hle_scnkey(c64_t *c) {
    uint8_t *r = c->ram;
    bool shift = (c->kbd[1] & 0x80) || (c->kbd[6] & 0x10);
    int code = 64;
    for (int col = 0; col < 8 && code == 64; col++) {
        for (int row = 0; row < 8; row++) {
            int k = col * 8 + row;
            if (k == 15 || k == 52 || k == 58 || k == 61) continue;   /* modifiers */
            if (c->kbd[col] & (1 << row)) { code = k; break; }
        }
    }
    r[0x28D] = shift ? 1 : 0;
    if (code != r[0xC5] && code != 64) {
        uint8_t ch = key_petscii[shift ? 1 : 0][code];
        if (ch && r[0xC6] < 10) r[0x277 + r[0xC6]++] = ch;
    }
    r[0xC5] = r[0xCB] = (uint8_t)code;
}

static uint8_t hle_getin(c64_t *c) {
    uint8_t *r = c->ram;
    if (!r[0xC6]) return 0;
    uint8_t ch = r[0x277];
    memmove(&r[0x277], &r[0x278], 9);
    r[0xC6]--;
    return ch;
}

/* --- minimal screen editor --- */
/* screen memory (1K aligned, so it never crosses a 16K chunk) */
static uint8_t *scr_ptr(c64_t *c) {
    uint16_t s = (c->ram[0x288] << 8) & 0xFC00;
    return &c->bank[s >> 14][s & 0x3FFF];
}

static void scr_scroll(c64_t *c) {
    uint8_t *s = scr_ptr(c);
    memmove(s, s + 40, 960);
    memset(s + 960, 0x20, 40);
    memmove(&c->cram[0], &c->cram[40], 960);
    memset(&c->cram[960], c->ram[0x286] & 15, 40);
}

static void hle_cls(c64_t *c) {
    memset(scr_ptr(c), 0x20, 1000);
    memset(c->cram, c->ram[0x286] & 15, 1000);
    c->ram[0xD3] = c->ram[0xD6] = 0;
}

static void hle_chrout(c64_t *c, uint8_t ch) {
    uint8_t *r = c->ram;
    int col = r[0xD3], row = r[0xD6];
    static const uint8_t colcodes[16] = {0x90, 0x05, 0x1C, 0x9F, 0x9C, 0x1E, 0x1F, 0x9E,
                                          0x81, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B};
    for (int i = 0; i < 16; i++) {
        if (ch == colcodes[i]) { r[0x286] = i; return; }
    }
    switch (ch) {
        case 0x0D: case 0x8D: col = 0; row++; r[0xC7] = 0; break;
        case 0x11: row++; break;
        case 0x91: if (row) row--; break;
        case 0x1D: if (++col >= 40) { col = 0; row++; } break;
        case 0x9D: if (col) col--; else if (row) { row--; col = 39; } break;
        case 0x93: hle_cls(c); return;
        case 0x13: col = row = 0; break;
        case 0x12: r[0xC7] = 1; return;
        case 0x92: r[0xC7] = 0; return;
        case 0x0E: c->vic[0x18] |= 0x02; return;
        case 0x8E: c->vic[0x18] &= ~0x02; return;
        case 0x08: case 0x09: case 0x14: case 0x94: return;
        default: {
            uint8_t sc;
            if (ch < 0x20 || (ch >= 0x80 && ch < 0xA0)) return;
            if (ch < 0x40) sc = ch;
            else if (ch < 0x60) sc = ch - 0x40;
            else if (ch < 0x80) sc = ch - 0x20;
            else if (ch < 0xC0) sc = ch - 0x40;
            else if (ch < 0xFF) sc = ch - 0x80;
            else sc = 0x5E;
            if (r[0xC7]) sc |= 0x80;
            uint16_t o = row * 40 + col;
            scr_ptr(c)[o] = sc;
            c->cram[o] = r[0x286] & 15;
            if (++col >= 40) { col = 0; row++; }
            break;
        }
    }
    while (row > 24) { scr_scroll(c); row--; }
    r[0xD3] = col;
    r[0xD6] = row;
}

static void set_nz(c64_t *c, uint8_t v) {
    c->p = (c->p & ~0x82) | (v & 0x80) | (v ? 0 : 0x02);
}

static void hle_trap(c64_t *c, uint16_t addr) {
    switch (addr) {
        case 0xEA31:            /* IRQ: keyboard scan, then fall through to the jiffy clock */
        case 0xFF9F:            /* SCNKEY */
            hle_scnkey(c);
            break;
        case 0xFFE4:            /* GETIN */
        case 0xFFCF:            /* CHRIN (no line editor; behaves like GETIN) */
            c->a = hle_getin(c);
            set_nz(c, c->a);
            c->p &= ~0x01;
            break;
        case 0xFFD2:            /* CHROUT */
        case 0xE716:
            hle_chrout(c, c->a);
            c->p &= ~0x01;
            break;
        case 0xE544:            /* clear screen */
        case 0xE55F:
            hle_cls(c);
            break;
        case 0xAB1E: {          /* BASIC STROUT: print zero-terminated string at A/Y */
            uint16_t p = c->a | (c->y << 8);
            for (int i = 0; i < 1024; i++) {
                uint8_t ch = mem_read(c, (uint16_t)(p + i));
                if (!ch) break;
                hle_chrout(c, ch);
            }
            break;
        }
        case 0xFFF0:            /* PLOT */
            if (c->p & 1) { c->x = c->ram[0xD6]; c->y = c->ram[0xD3]; }
            else { c->ram[0xD6] = c->x; c->ram[0xD3] = c->y; }
            c->p &= ~1;
            break;
        default:
            break;
    }
}

static void hle_trap_at(uint8_t *rom, uint16_t base, uint16_t addr) {
    rom[addr - base] = 0x02;          /* trap */
    rom[addr - base + 1] = 0x60;      /* RTS */
}

static void build_hle_traps(void) {
    static const uint16_t k[] = {0xFF9F, 0xFFE4, 0xFFCF, 0xFFD2, 0xE716, 0xE544, 0xE55F};
    for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        if (k[i] >= 0xFF81) {
            /* jump table entries are only 3 bytes apart: JMP to a trap in free space */
            uint16_t t = 0xE200 + i * 4;
            hle_trap_at(hle_kernal, 0xE000, t);
            hle_kernal[t - 0xE000 + 1] = 0x60;
            hle_kernal[k[i] - 0xE000] = 0x4C;
            hle_kernal[k[i] - 0xE000 + 1] = t & 0xFF;
            hle_kernal[k[i] - 0xE000 + 2] = t >> 8;
        } else {
            hle_trap_at(hle_kernal, 0xE000, k[i]);
        }
    }
    memset(hle_basic, 0x60, sizeof(hle_basic));
    hle_trap_at(hle_basic, 0xA000, 0xAB1E);
}

/* maps a stub-ROM trap address back to the routine it implements */
static uint16_t hle_trap_id(uint16_t addr) {
    static const uint16_t k[] = {0xFF9F, 0xFFE4, 0xFFCF, 0xFFD2, 0xE716, 0xE544, 0xE55F};
    if (addr >= 0xE200 && addr < 0xE200 + 4 * (sizeof(k) / sizeof(k[0])) && !((addr - 0xE200) & 3))
        return k[(addr - 0xE200) / 4];
    return addr;
}
