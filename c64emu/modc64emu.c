/*
 * MicroPython binding for the C64 emulator core.
 *
 *   import c64emu
 *   c64emu.init(prg_bytes [, kernal, basic, chargen])  -> start address
 *   c64emu.set_fb(buf, width, height [, mode])          buf: RGB565 framebuffer (badge format)
 *       mode 0  : scale the 200 C64 lines to `height` lines
 *       mode >0 : crop, starting at C64 display line (mode - 1)
 *   c64emu.frame(joy [, render])     run one PAL frame (20 ms of C64 time)
 *   c64emu.key(col, row, down)       C64 keyboard matrix
 *   c64emu.restore()                 RESTORE key (NMI)
 *   c64emu.peek(addr) / poke(addr, v)
 *   c64emu.deinit()
 */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("O2")   /* see c64.c */
#endif

#include <string.h>
#include "py/runtime.h"
#include "py/obj.h"
#include "py/mphal.h"
#include "c64.h"

/* ESP_PLATFORM isn't defined for MicroPython user C modules, so detect the IDF by its headers */
#if defined(__has_include)
#if __has_include("esp_heap_caps.h")
#define C64_ON_IDF 1
#endif
#endif

#ifdef C64_ON_IDF
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#endif

#define JOY_ALL (C64_JOY_UP | C64_JOY_DOWN | C64_JOY_LEFT | C64_JOY_RIGHT | C64_JOY_FIRE)

typedef struct {
    c64_t c;
    uint8_t *fb;
    int fb_w, fb_h;
    int16_t src2out[C64_SCREEN_H];
    uint16_t pal[16];         /* already in panel byte order */
    bool render;
    uint8_t *roms;            /* copies of user supplied ROMs (or NULL) */
} emu_t;

static emu_t *emu = NULL;
static uint8_t *emu_bank[4];

/* internal RAM we always leave free for WiFi/ESP-NOW and IDF */
#define INTERNAL_RESERVE (48 * 1024)

/* 16K RAM chunk: internal SRAM if there's room (much faster), else PSRAM */
static void *alloc_chunk(size_t n) {
#ifdef C64_ON_IDF
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >= n + INTERNAL_RESERVE) {
        void *p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (p) return p;
    }
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(n);
#endif
}

static void *alloc_fast(size_t n) {
#ifdef C64_ON_IDF
    void *p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p;
#else
    return malloc(n);
#endif
}

static void free_fast(void *p) {
#ifdef C64_ON_IDF
    heap_caps_free(p);
#else
    free(p);
#endif
}

static void line_cb(void *ctx, int line, const uint8_t *px) {
    emu_t *e = ctx;
    if (!e->render || !e->fb) return;
    int row = e->src2out[line];
    if (row < 0) return;
    uint16_t *dst = (uint16_t *)(e->fb + row * e->fb_w * 2);
    int w = e->fb_w < C64_SCREEN_W ? e->fb_w : C64_SCREEN_W;
    const uint16_t *pal = e->pal;
    for (int x = 0; x < w; x++) dst[x] = pal[px[x] & 15];
}

static void build_palette(emu_t *e) {
    for (int i = 0; i < 16; i++) {
        uint32_t rgb = c64_palette[i];
        uint8_t r = rgb >> 16, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
        /* same as ST7789.rgb() in the badge driver: byte-swapped RGB565, inverted */
        uint16_t v = ((b & 0xF8) << 5) | ((g & 0x1C) << 11) | ((g & 0xE0) >> 5) | (r & 0xF8);
        e->pal[i] = v ^ 0xFFFF;
    }
}

static void build_map(emu_t *e, int mode) {
    for (int y = 0; y < C64_SCREEN_H; y++) e->src2out[y] = -1;
    if (mode == 0) {
        int h = e->fb_h < C64_SCREEN_H ? e->fb_h : C64_SCREEN_H;
        for (int r = 0; r < h; r++) {
            int src = (r * C64_SCREEN_H + C64_SCREEN_H / 2) / h;
            if (src >= C64_SCREEN_H) src = C64_SCREEN_H - 1;
            e->src2out[src] = r;
        }
    } else {
        int off = mode - 1;
        for (int r = 0; r < e->fb_h; r++) {
            int src = r + off;
            if (src >= 0 && src < C64_SCREEN_H) e->src2out[src] = r;
        }
    }
}

static void emu_free(void) {
    if (emu) {
        if (emu->roms) free_fast(emu->roms);
        free_fast(emu);
        emu = NULL;
    }
    for (int i = 0; i < 4; i++) {
        if (emu_bank[i]) free_fast(emu_bank[i]);
        emu_bank[i] = NULL;
    }
}

static const uint8_t *rom_arg(size_t nargs, const mp_obj_t *args, size_t idx, size_t len, uint8_t *dst) {
    if (nargs <= idx || args[idx] == mp_const_none) return NULL;
    mp_buffer_info_t bi;
    mp_get_buffer_raise(args[idx], &bi, MP_BUFFER_READ);
    if (bi.len != len) mp_raise_ValueError(MP_ERROR_TEXT("bad ROM size"));
    memcpy(dst, bi.buf, len);
    return dst;
}

static mp_obj_t c64emu_init(size_t nargs, const mp_obj_t *args) {
    mp_buffer_info_t prg;
    mp_get_buffer_raise(args[0], &prg, MP_BUFFER_READ);
    emu_free();
    emu = alloc_fast(sizeof(emu_t));
    bool ok = emu != NULL;
    for (int i = 0; i < 4 && ok; i++) {
        emu_bank[i] = alloc_chunk(0x4000);
        ok = emu_bank[i] != NULL;
    }
    if (!ok) {
        emu_free();
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("c64emu: out of memory"));
    }
    memset(emu, 0, sizeof(*emu));
    const uint8_t *kernal = NULL, *basic = NULL, *chargen = NULL;
    if (nargs > 1) {
        emu->roms = alloc_fast(8192 + 8192 + 4096);
        if (!emu->roms) {
            emu_free();
            mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("c64emu: out of memory"));
        }
        kernal = rom_arg(nargs, args, 1, 8192, emu->roms);
        basic = rom_arg(nargs, args, 2, 8192, emu->roms + 8192);
        chargen = rom_arg(nargs, args, 3, 4096, emu->roms + 16384);
    }
    c64_init(&emu->c, emu_bank, kernal, basic, chargen);
    emu->c.line_cb = line_cb;
    emu->c.line_ctx = emu;
    build_palette(emu);
    int start = c64_boot_prg(&emu->c, prg.buf, prg.len);
    if (start < 0) {
        emu_free();
        mp_raise_ValueError(MP_ERROR_TEXT("bad PRG"));
    }
    return MP_OBJ_NEW_SMALL_INT(start);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(c64emu_init_obj, 1, 4, c64emu_init);

static emu_t *need_emu(void) {
    if (!emu) mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("c64emu not initialised"));
    return emu;
}

static mp_obj_t c64emu_set_fb(size_t nargs, const mp_obj_t *args) {
    emu_t *e = need_emu();
    mp_buffer_info_t bi;
    mp_get_buffer_raise(args[0], &bi, MP_BUFFER_WRITE);
    int w = mp_obj_get_int(args[1]), h = mp_obj_get_int(args[2]);
    int mode = nargs > 3 ? mp_obj_get_int(args[3]) : 0;
    if (w <= 0 || h <= 0 || (size_t)(w * h * 2) > bi.len) mp_raise_ValueError(MP_ERROR_TEXT("buffer too small"));
    e->fb = bi.buf;
    e->fb_w = w;
    e->fb_h = h;
    build_map(e, mode);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(c64emu_set_fb_obj, 3, 4, c64emu_set_fb);

static mp_obj_t c64emu_frame(size_t nargs, const mp_obj_t *args) {
    emu_t *e = need_emu();
    e->c.joy2 = mp_obj_get_int(args[0]) & JOY_ALL;
    e->render = nargs > 1 ? mp_obj_is_true(args[1]) : true;
    c64_run_frame(&e->c);
    return mp_obj_new_bool(!e->c.jammed);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(c64emu_frame_obj, 1, 2, c64emu_frame);

static mp_obj_t c64emu_key(mp_obj_t col, mp_obj_t row, mp_obj_t down) {
    c64_key(&need_emu()->c, mp_obj_get_int(col), mp_obj_get_int(row), mp_obj_is_true(down));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(c64emu_key_obj, c64emu_key);

static mp_obj_t c64emu_restore(void) {
    c64_restore(&need_emu()->c);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(c64emu_restore_obj, c64emu_restore);

static mp_obj_t c64emu_peek(mp_obj_t addr) {
    return MP_OBJ_NEW_SMALL_INT(c64_peek(&need_emu()->c, mp_obj_get_int(addr) & 0xFFFF));
}
static MP_DEFINE_CONST_FUN_OBJ_1(c64emu_peek_obj, c64emu_peek);

static mp_obj_t c64emu_poke(mp_obj_t addr, mp_obj_t v) {
    c64_poke(&need_emu()->c, mp_obj_get_int(addr) & 0xFFFF, mp_obj_get_int(v) & 0xFF);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(c64emu_poke_obj, c64emu_poke);

/* diagnostics: (internal chunk mask, emu address, us for n CPU steps, us for one frame) */
static int internal_mask(void) {
    int m = 0;
#ifdef C64_ON_IDF
    for (int i = 0; i < 4; i++) {
        if (emu_bank[i] && esp_ptr_internal(emu_bank[i])) m |= 1 << i;
    }
#endif
    return m;
}

static mp_obj_t c64emu_info(mp_obj_t n_in) {
    emu_t *e = need_emu();
    int n = mp_obj_get_int(n_in);
    mp_uint_t t0 = mp_hal_ticks_us();
    for (int i = 0; i < n; i++) c64_step(&e->c);
    mp_uint_t t1 = mp_hal_ticks_us();
    bool r = e->render;
    e->render = false;
    c64_run_frame(&e->c);
    e->render = r;
    mp_uint_t t2 = mp_hal_ticks_us();
    mp_obj_t t[4] = {
        MP_OBJ_NEW_SMALL_INT(internal_mask()),
        mp_obj_new_int_from_uint((uintptr_t)emu),
        mp_obj_new_int_from_uint(t1 - t0),
        mp_obj_new_int_from_uint(t2 - t1),
    };
    return mp_obj_new_tuple(4, t);
}
static MP_DEFINE_CONST_FUN_OBJ_1(c64emu_info_obj, c64emu_info);

/* diagnostics: (free internal, largest internal block, bank0..3 addresses) */
static mp_obj_t c64emu_mem(void) {
    mp_obj_t t[6];
#ifdef C64_ON_IDF
    t[0] = mp_obj_new_int_from_uint(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    t[1] = mp_obj_new_int_from_uint(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
#else
    t[0] = t[1] = MP_OBJ_NEW_SMALL_INT(0);
#endif
    for (int i = 0; i < 4; i++) t[2 + i] = mp_obj_new_int_from_uint((uintptr_t)emu_bank[i]);
    return mp_obj_new_tuple(6, t);
}
static MP_DEFINE_CONST_FUN_OBJ_0(c64emu_mem_obj, c64emu_mem);

/* calibration: (us, cpu cycles) for n iterations of a dependent multiply-add loop */
static mp_obj_t c64emu_calib(mp_obj_t n_in) {
    uint32_t n = mp_obj_get_int(n_in);
    volatile uint32_t sink;
    uint32_t x = 1;
    uint32_t c0 = 0, c1 = 0;
#ifdef C64_ON_IDF
    __asm__ volatile ("rsr %0, ccount" : "=r"(c0));
#endif
    mp_uint_t t0 = mp_hal_ticks_us();
    for (uint32_t i = 0; i < n; i++) x = x * 1103515245u + 12345u;
    sink = x;
    (void)sink;
    mp_uint_t t1 = mp_hal_ticks_us();
#ifdef C64_ON_IDF
    __asm__ volatile ("rsr %0, ccount" : "=r"(c1));
#endif
    mp_obj_t t[2] = { mp_obj_new_int_from_uint(t1 - t0), mp_obj_new_int_from_uint(c1 - c0) };
    return mp_obj_new_tuple(2, t);
}
static MP_DEFINE_CONST_FUN_OBJ_1(c64emu_calib_obj, c64emu_calib);

static mp_obj_t c64emu_deinit(void) {
    emu_free();
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(c64emu_deinit_obj, c64emu_deinit);

static const mp_rom_map_elem_t c64emu_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_c64emu) },
    { MP_ROM_QSTR(MP_QSTR_init), MP_ROM_PTR(&c64emu_init_obj) },
    { MP_ROM_QSTR(MP_QSTR_set_fb), MP_ROM_PTR(&c64emu_set_fb_obj) },
    { MP_ROM_QSTR(MP_QSTR_frame), MP_ROM_PTR(&c64emu_frame_obj) },
    { MP_ROM_QSTR(MP_QSTR_key), MP_ROM_PTR(&c64emu_key_obj) },
    { MP_ROM_QSTR(MP_QSTR_restore), MP_ROM_PTR(&c64emu_restore_obj) },
    { MP_ROM_QSTR(MP_QSTR_peek), MP_ROM_PTR(&c64emu_peek_obj) },
    { MP_ROM_QSTR(MP_QSTR_poke), MP_ROM_PTR(&c64emu_poke_obj) },
    { MP_ROM_QSTR(MP_QSTR_deinit), MP_ROM_PTR(&c64emu_deinit_obj) },
    { MP_ROM_QSTR(MP_QSTR_info), MP_ROM_PTR(&c64emu_info_obj) },
    { MP_ROM_QSTR(MP_QSTR_mem), MP_ROM_PTR(&c64emu_mem_obj) },
    { MP_ROM_QSTR(MP_QSTR_calib), MP_ROM_PTR(&c64emu_calib_obj) },
    { MP_ROM_QSTR(MP_QSTR_JOY_UP), MP_ROM_INT(C64_JOY_UP) },
    { MP_ROM_QSTR(MP_QSTR_JOY_DOWN), MP_ROM_INT(C64_JOY_DOWN) },
    { MP_ROM_QSTR(MP_QSTR_JOY_LEFT), MP_ROM_INT(C64_JOY_LEFT) },
    { MP_ROM_QSTR(MP_QSTR_JOY_RIGHT), MP_ROM_INT(C64_JOY_RIGHT) },
    { MP_ROM_QSTR(MP_QSTR_JOY_FIRE), MP_ROM_INT(C64_JOY_FIRE) },
};
static MP_DEFINE_CONST_DICT(c64emu_globals, c64emu_globals_table);

const mp_obj_module_t c64emu_user_cmodule = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&c64emu_globals,
};

MP_REGISTER_MODULE(MP_QSTR_c64emu, c64emu_user_cmodule);
