/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * The design (the device clock driven by the audio the worklet asks for, the exports below, the saved
 * flash handed back before boot) follows X0X's browser build, web/emu/x0x_web.c of charlesvestal/fm1-x0x
 * (GPL-3.0), a Felucca fork. */
/* Felucca in the browser: the firmware's sources, as the host tests build them (tests/hostsim.c: libc,
 * engines, voices, FX, sequencer; then the UI, main.c, storage and projects, in src/felucca.c's order),
 * compiled to WebAssembly and run in an AudioWorklet against a simulated FM-1:
 *   - the device clock: TIMER4 ticks (24 MHz) and fm1_ms advance with the audio the worklet asks for; the
 *     audio ISR (audio.c fm1_alnk0_irq, the real one) renders each I2S half (HALF_FRAMES) as the DMA would
 *     ask for it, and the main loop (main.c's, below in web_frame) runs every 15 ms, with ui_input on every
 *     millisecond in between as main.c's wait loop calls it;
 *   - the panel: buttons and encoders by their printed labels (panel.c's table maps them to the matrix),
 *     the keys as fm1_in.notes, the LEDs read back from fm1_led / fm1_led_dim through the key matrix;
 *   - the screen: lcd_fill / lcd_blit into a 240 x 240 RGB565 frame (the panel's byte order);
 *   - the flash: a 1 MiB NOR image behind storage.c's hooks (settings, projects, user presets, the user
 *     sample slots read through it as XIP); the page keeps its storage sectors and gives them back at boot.
 * Not here: USB (MIDI, audio, the editor, updates), TRS MIDI, the serial console, the battery (full), the
 * crash / UBOOT paths. Nothing of the firmware changes for this file.
 *   web/emu/build.sh  ->  build/emu/{felucca.wasm, worklet.js, index.html} */
#include <stdint.h>

#define FELUCCA_WEB 1
#ifndef FELUCCA_CDC
#define FELUCCA_CDC 1                    /* as src/felucca.c: MENU > USB SERIAL is there (nothing behind it) */
#endif
#define FELUCCA_FLASH 1
#ifndef WEB_EDITOR
#define WEB_EDITOR 1                     /* ARBI MPE 1: the virtual FM-1 answers the web suite's SysEx (editor.c) */
#endif
#define FELUCCA_OTA WEB_EDITOR           /* (the SysEx plumbing of usb.c and editor.c; no updates: ota.c is not here) */
#define FELUCCA_UAC 0
#define FELUCCA_UART 0
#ifndef FELUCCA_VERSION
#define FELUCCA_VERSION "WEB"
#endif

static uint8_t nor[0x100000];            /* the SPI NOR (erased: 0xFF) */
#define SMP_USER_XIP(k) ((const uint8_t *)nor + SMP_USER_BASE + (k) * SMP_USER_SIZE)   /* eng_sample.c */
#define main hostsim_main
#include "../../tests/hostsim.c"
#undef main

/* ------------------------------------------------------------ the clock --- */
#define FM1_TICKS_PER_US 24u             /* TIMER4: 24 MHz */
static uint32_t web_ticks;
static uint32_t fm1_ticks(void) { return web_ticks; }

/* ------------------------------------------------------ audio (ALNK0) --- */
static uint32_t web_half;                /* the half the next render fills */
#define FM1_AUDIO_HALF 1u
static uint8_t fm1_audio_pending(void) { return FM1_AUDIO_HALF; }
static void fm1_audio_ack_aux(uint8_t p) { (void)p; }
static uint32_t fm1_audio_free_half(void) { return web_half; }
static void fm1_audio_ack_half(void) {}
static void fm1_audio_init(int32_t *buf, uint32_t words, void (*isr)(void), uint32_t prio)
{ (void)buf; (void)words; (void)isr; (void)prio; }
static void fm1_audio_stop(void) {}
void isr_alnk0(void) {}
#include "../../firmware/src/audio.c"

/* ------------------------------------------------------------ the panel --- */
#define FM1_NCOL 11u
static const int8_t FM1_KEYMAP[6][FM1_NCOL] = {      /* as hal/fm1_input.h: key id at (column, row bit) */
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
    { 5, 11,  4, 10,  3,  9,  2,  8, -1, -1, -1},
    {34, 35, 36, 37, 38, 40, 39, 13,  7,  6, 12},
    {23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33},
    { 0,  1, 15, 14, 17, 16, 19, 18, 20, 21, 22},
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
};
static uint8_t fm1_led[FM1_NCOL], fm1_led_dim[FM1_NCOL], fm1_led_breath[FM1_NCOL], fm1_led_mid[FM1_NCOL];
static uint32_t web_dim_lo;
static void fm1_led_dim_level(uint32_t lo) { web_dim_lo = lo; }
/* the power-on LED sweep (hal/fm1_input.h fm1_led_anim_start, the picture hal/fm1_led_anim.h): its frame from the
 * clock (a scan frame 1.1 ms), the page draws each LED's level (web_anim_levels); at its end, or on a key or a button
 * down, the last picture (the glow everywhere, or dark) and the UI's LEDs from the next frame, as the scan does */
#include "../../firmware/hal/fm1_led_anim.h"
static uint32_t web_anim_t0, web_anim_glow, web_anim_run, web_anim_idle;   /* (idle: 1.2's idle animation, MENU >
                                                                              * ANIM IDLE: fm1_idle_level, endless) */
static uint32_t web_anim_frame(void) { return (web_ticks - web_anim_t0) / (1100u * FM1_TICKS_PER_US); }
static void fm1_led_anim_start(uint32_t glow)
{
    web_anim_idle = 0;
    memset(fm1_led, 0, sizeof fm1_led);
    memset(fm1_led_dim, 0, sizeof fm1_led_dim);
    memset(fm1_led_breath, 0, sizeof fm1_led_breath);
    memset(fm1_led_mid, 0, sizeof fm1_led_mid);
    web_anim_t0 = web_ticks;
    web_anim_glow = glow != 0u;
    web_anim_run = 1;
}
static int fm1_led_anim_on(void)
{
    if (web_anim_run && web_anim_idle && (fm1_in.notes || fm1_in.buttons))
        web_anim_run = 0;                       /* (the idle animation: ended, the UI's LEDs from now) */
    if (web_anim_run && !web_anim_idle && (web_anim_frame() >= FM1_ANIM_FRAMES || fm1_in.notes || fm1_in.buttons)) {
        uint32_t c, r;
        web_anim_run = 0;
        for (c = 0; c < FM1_NCOL; c++)
            for (r = 1; r < 5u; r++)
                if (web_anim_glow && FM1_KEYMAP[r][c] >= 0)
                    fm1_led_dim[c] |= (uint8_t)(1u << r);
    }
    return (int)web_anim_run;
}
static void fm1_led_idle_start(uint32_t glow)
{
    fm1_led_anim_start(glow);
    web_anim_idle = 1;
}
static int fm1_led_idle_on(void) { return fm1_led_anim_on() && web_anim_idle; }
static void fm1_led_anim_stop(void) { web_anim_run = 0; }
static uint32_t web_pressed, web_released, web_notes_pressed;
static int32_t web_enc_steps[7];
static uint32_t fm1_input_edges(uint32_t *released)
{
    uint32_t p = web_pressed;
    if (released)
        *released = web_released;
    web_pressed = web_released = 0;
    return p;
}
static uint32_t fm1_input_note_edges(void) { uint32_t n = web_notes_pressed; web_notes_pressed = 0; return n; }
static int32_t fm1_enc_take(uint32_t e) { int32_t s = web_enc_steps[e % 7u]; web_enc_steps[e % 7u] = 0; return s; }
static void fm1_input_init(void) {}
static void fm1_input_tick(void) {}
static void fm1_wdt_feed(void) {}
static void fm1_irq_off(void) {}
static void fm1_irq_on(void) {}

/* ----------------------------------------------------------- the screen --- */
static uint16_t web_fb[240 * 240];       /* RGB565 as the panel gets it (high byte first) */
static uint32_t web_draws;
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    uint16_t sw = (uint16_t)((c >> 8) | (c << 8));
    for (j = 0; j < h && y + j < 240u; j++)
        for (i = 0; i < w && x + i < 240u; i++)
            web_fb[(y + j) * 240u + x + i] = sw;
    web_draws++;
}
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *p)
{
    uint32_t i, j;
    for (j = 0; j < h && y + j < 240u; j++)
        for (i = 0; i < w && x + i < 240u; i++)
            web_fb[(y + j) * 240u + x + i] = p[j * w + i];
    web_draws++;
}
static void lcd_sync(void) {}
static void lcd_power(uint32_t s)              /* MENU > SCREEN OFF (lcd.c): off, the page dark; on: redrawn before */
{
    if (!s) {
        memset(web_fb, 0, sizeof web_fb);
        web_draws++;
    }
}
static void lcd_wake_now(void) {}
static void lcd_init(void) {}

#include "../../firmware/src/gfx.c"
#include "../../firmware/src/panel.c"
#include "../../firmware/src/ui.c"
#include "../../firmware/src/menu_items.c"
#include "../../firmware/src/icons.c"
#include "../../firmware/src/ui_graph.c"
/* ARBI MPE 1: what the four knob cards show (ui_draw.c draw_column), for the Stream Deck dials (web/emu/index.html
 * sdBridge): label, value, unit, ratio 0..1000 (-1 none), dim; gen counts the changes */
static struct web_card_s { char label[16], val[16], unit[12]; int32_t ratio, dim, gen; } web_card[4];
static int32_t web_card_gen;
static void web_card_put(uint32_t c, const char *l, const char *v, const char *u, int32_t r, int dim)
{
    struct web_card_s *k = &web_card[c & 3u], o = *k;
    str_cpy(k->label, l, sizeof k->label);
    str_cpy(k->val, v, sizeof k->val);
    str_cpy(k->unit, u, sizeof k->unit);
    k->ratio = r;
    k->dim = dim;
    if (memcmp(&o, k, sizeof o))
        k->gen = ++web_card_gen;
}
#define WEB_CARD(c, l, v, u, r, d) web_card_put(c, l, v, u, r, d)
#include "../../firmware/src/ui_draw.c"
#include "../../firmware/src/ui_menu.c"
#include "../../firmware/src/ui_input.c"
#include "../../firmware/src/ui_layer.c"

/* ------------------------------------------------------------ the flash --- */
static uint32_t web_flash_writes;
static uint8_t flash_ok;
static int st_read(uint32_t off, void *dst, uint32_t n)
{
    if (off >= sizeof nor || n > sizeof nor - off)
        return -1;
    memcpy(dst, nor + off, n);
    return 0;
}
static int st_erase(uint32_t off)
{
    if (off >= sizeof nor || 4096u > sizeof nor - off)
        return -8;
    memset(nor + (off & ~4095u), 0xFF, 4096);
    web_flash_writes++;
    return 0;
}
static int st_prog(uint32_t off, const void *src, uint32_t n)       /* NOR: a write only clears bits */
{
    const uint8_t *s = src;
    uint32_t i;
    if (off >= sizeof nor || n > sizeof nor - off)
        return -8;
    for (i = 0; i < n; i++)
        nor[off + i] &= s[i];
    web_flash_writes++;
    return 0;
}
static uint32_t irq_save(void) { return 0; }
static void irq_restore(uint32_t f) { (void)f; }
static uint32_t fl_jedec_ram(void) { return 0x856014u; }             /* the FM-1's part (project.c) */
static void fl_plain_window_init(void) {}
#define FL_FAR(fn) (fn)
#include "../../firmware/src/storage.c"
#include "../../firmware/src/upreset.c"
#include "../../firmware/src/project.c"
#if WEB_EDITOR
/* ARBI MPE 1, the virtual FM-1: the web editor's handler (editor.c, with editor_sound.c and editor_take.c) as the
 * FM-1 runs it. SysEx comes in through usb.c's sysex_byte (web_sysex), replies leave through its SysEx queue
 * (web_sysex_out). The user sample slots live in the same RAM flash as everything else. */
static uint8_t web_sx_out_buf[65536];   /* the device's SysEx out, as bytes (F0 .. F7 frames), until web_sysex_out */
static uint32_t web_sx_out_n;
static void web_sx_drain(void)
{
    while (so_r != so_w) {
        uint32_t p = sx_out_q[so_r++ % SXQ], cin = p & 15u, i;
        uint32_t n = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : 1u;
        for (i = 0; i < n && web_sx_out_n < sizeof web_sx_out_buf; i++)
            web_sx_out_buf[web_sx_out_n++] = (uint8_t)(p >> (8u * (i + 1u)));
    }
}
static uint32_t ota_now_ms(void) { return fm1_ms; }
static void ota_idle(void) { web_sx_drain(); }
static void audio_silence(void) {}
static void fl_inval(uint32_t off, uint32_t n) { (void)off; (void)n; }
static int fl_erase4k(uint32_t off, uint32_t *took) { *took = 0; return st_erase(off); }
static int fl_write(uint32_t off, const void *p, uint32_t n) { return st_prog(off, p, n); }
static void ota_service(void) {}
static void ota_boot_cleanup(void) {}
static void ota_session(void) {}
#include "../../firmware/src/editor.c"
#endif

/* ------------------------------------------------- main.c and its HAL --- */
#if FELUCCA_CPU2
typedef struct { uint32_t magic, count, vec, pc, emu, dbg, rets, core; } fm1_crash_t;
#else
typedef struct { uint32_t magic, count, vec, pc, emu, dbg, rets; } fm1_crash_t;
#endif
#define FM1_CRASH_MAGIC 0x43525348u
static fm1_crash_t fm1_crash;                     /* (none: main.c boot_leds runs the sweep) */
static struct { uint8_t p3_rst, wdt_con; uint32_t rst_src; } fm1_boot;
uint32_t _data_start[1], _data_end[1], _data_load[1], _bss_start[1], _bss_end[1];
uint32_t _pool_start[1], _pool_end[1], _rt_start[1], _rt_end[1], _rt_load[1];
static uint32_t web_master_adc = 700;   /* MASTER, 0..1023 as the ADC reads it */
enum { FM1_ADC_BATT = 3, FM1_ADC_MASTER = 4 };
static int32_t fm1_adc_read(uint32_t ch) { return ch == FM1_ADC_MASTER ? (int32_t)web_master_adc : 620; }
static void fm1_adc_init(void) {}
static void fm1_timer5_ack(void) {}
static void fm1_timer5_start(void (*isr)(void), uint32_t prio) { (void)isr; (void)prio; }
void isr_timer5(void) {}
static void fm1_reboot(void) {}
static void fm1_vdc14_raise(uint32_t level) { (void)level; }    /* (main.c fm1_cstart: the supplies, hardware only) */
static void fm1_sysvdd_raise(uint32_t level) { (void)level; }
static void fm1_enter_uboot(void) {}
static void fm1_guard_lock_top(void) {}
static void fm1_irq_enable_all(void) {}
static void fm1_irq_init(void) {}
static void fm1_time_init(void) {}
static void fm1_reset_reason(void) {}
static void fm1_wdt_arm(uint32_t v) { (void)v; }
static void fm1_mailbox_clear(void) {}
static void fm1_guard_enable(uint32_t m) { (void)m; }
enum { FM1_GUARD_STACK = 1, FM1_GUARD_WRITE = 2, FM1_GUARD_BUS = 4, FM1_GUARD_PC = 8 };
#if FELUCCA_CPU2
/* the second core (hal/fm1_cpu1.h): none here, one core whatever MENU > 2ND CORE says (fx.c mix_block's C1_ON() is 0
 * without felucca.c's macros) */
uint32_t _c1_start[1], _c1_end[1], _c1_load[1];
static uint8_t fm1_c1_on, fm1_c1_gave_up;
static void fm1_cpu1_halt(void) {}
static int fm1_cpu1_start(void) { return -1; }
static void fm1_guard_pc_open(void) {}
#endif
#if FELUCCA_CDC
static void cdc_task(void) {}
#endif
/* main.c's calls into the USB driver (registers): nothing here (usb.c's own functions stay as they are) */
#define usb_poll() ((void)0)
#define usb_start() ((void)0)
#define usb_retry(ms) ((void)(ms))
#define usb_detach() ((void)0)
#include "../../firmware/src/master.c"
#include "../../firmware/src/main.c"
#undef usb_poll
#undef usb_start
#undef usb_retry
#undef usb_detach

/* --------------------------------------------------------- the device --- */
static uint32_t web_booted, web_boot_ms, web_last_frame;

/* main.c fm1_main's boot, up to the main loop (no USB, no UART, no panel setup) */
static void web_power_on(void)
{
    persist_boot();
    settings_init();
    usb_serial_apply();
    lcd_init();
    draw_splash();                        /* main.c: the splash (ui_draw.c) */
    memset(&felucca_dbg, 0, sizeof felucca_dbg);
    felucca_dbg.magic = DBG_MAGIC;
    fm1_input_init();
    fm1_adc_init();
    panel_init();
    felucca_init();
    master_boot();                        /* main.c (#137): the pot's level from the first block */
    kb_boot_hold = 1;                     /* main.c (#137): the keys silent under the splash */
    audio_init();
    boot_leds();                          /* main.c: the power-on LED sweep, from the scan's start */
    if (!autosave_boot(boot_clean))       /* main.c: the last session's music (1.2, project.c); */
        song.g[G_ROUTE] = ROUTE_MPE;      /* main.c (MPE fork): without one, MIDI IN starts in MPE */
    web_boot_ms = fm1_ms + 1030u;        /* main.c: 30 + 1000 ms before the first frame (MPE fork: the splash ~1 s) */
    web_booted = 1;
}

/* one pass of main.c fm1_main's loop (what the browser has: no USB, editor, UBOOT, console) */
static void web_frame(void)
{
    int32_t b = fm1_adc_read(FM1_ADC_BATT);
    if (b > 0)
        song.batt_raw = song.batt_raw ? song.batt_raw + (b - song.batt_raw) / 32 : b;
    master_poll();
    felucca_dbg.ui_frames++;
    ui_input();
    settings_poll();
    autosave_poll();
    ui_leds();
    ui_draw();
}

/* output ring, stereo float, filled by web_ms, drained by web_render */
#define RING 4096u
static float ring[RING * 2];
static uint32_t ring_w, ring_r, web_samples_due;

/* one millisecond of the device: the clock, the audio halves due by now, the main loop */
static void web_ms(void)
{
    fm1_ms++;
    web_ticks += 1000u * FM1_TICKS_PER_US;
    web_samples_due += FS;
    while (web_samples_due >= 1000u * HALF_FRAMES) {      /* an I2S half: the audio ISR renders it */
        uint32_t k;
        const int32_t *o = &abuf[web_half * HALF_WORDS];
        web_samples_due -= 1000u * HALF_FRAMES;
        fm1_alnk0_irq();
        for (k = 0; k < HALF_FRAMES; k++) {
            uint32_t i = (ring_w++ % RING) * 2u;
            ring[i] = (float)o[2u * k] / 8388608.0f;
            ring[i + 1] = (float)o[2u * k + 1u] / 8388608.0f;
        }
        web_half ^= 1u;
    }
    if (!web_booted || (int32_t)(fm1_ms - web_boot_ms) < 0)
        return;
    if (web_boot_ms) {                                    /* main.c: the splash goes, the loop starts */
        web_boot_ms = 0;
        kb_boot_hold = 0;
        lcd_fill(0, 0, 240, 240, T_BG);
        web_last_frame = fm1_ms - 15u;
    }
    if (fm1_ms - web_last_frame >= 15u) {                /* main.c: a frame, then ui_input until 15 ms are over */
        web_last_frame = fm1_ms;
        web_frame();
    } else {
        ui_input();                                       /* main.c's wait loop */
    }
#if WEB_EDITOR
    ed_service();                                         /* main.c: the web editor's SysEx, every pass */
    web_sx_drain();
#endif
}

#define EXPORT __attribute__((used, visibility("default")))
#undef __attribute__

static float out_l[1024], out_r[1024];
EXPORT float *web_out_l(void) { return out_l; }
EXPORT float *web_out_r(void) { return out_r; }
/* n frames (<= 1024) into out_l / out_r: the device runs until they exist */
EXPORT void web_render(uint32_t n)
{
    uint32_t k;
    if (n > 1024u)
        n = 1024u;
    while (ring_w - ring_r < n)
        web_ms();
    for (k = 0; k < n; k++) {
        uint32_t i = (ring_r++ % RING) * 2u;
        out_l[k] = ring[i];
        out_r[k] = ring[i + 1];
    }
}

/* the flash: erased, then the page's saved sectors (web_nor), then boot */
EXPORT uint8_t *web_nor(void) { return nor; }
#if WEB_EDITOR
/* ARBI MPE 1, the virtual FM-1: SysEx from the web suite (n bytes put at web_sysex_in), as USB brings it; the
 * device's SysEx out (replies, pushes) is read with web_sysex_out_buf / web_sysex_out (its length; then cleared). */
static uint8_t web_sx_in_buf[65536];
EXPORT uint8_t *web_sysex_in(void) { return web_sx_in_buf; }
EXPORT void web_sysex(uint32_t n)
{
    uint32_t i;
    usb.config = 1;                                       /* "plugged in": usb.c sends SysEx only then */
    for (i = 0; i < n && i < sizeof web_sx_in_buf; i++) {
        sysex_byte(web_sx_in_buf[i]);
        if (web_sx_in_buf[i] == 0xF7u && web_booted) {    /* one frame at a time, as main.c's loop takes them */
            ed_service();
            web_sx_drain();
        }
    }
}
EXPORT uint8_t *web_sysex_out_buf(void) { return web_sx_out_buf; }
EXPORT uint32_t web_sysex_out(void) { uint32_t n; web_sx_drain(); n = web_sx_out_n; web_sx_out_n = 0; return n; }
#endif
EXPORT uint32_t web_nor_size(void) { return sizeof nor; }
EXPORT void web_nor_erase(void) { memset(nor, 0xFF, sizeof nor); }
EXPORT uint32_t web_flash_writes_count(void) { return web_flash_writes; }
EXPORT void web_boot(void)
{
    if (!web_booted)
        web_power_on();
}

/* input, by the printed labels: buttons bit b = B_FX .. B_OCTUP (panel.c), keys bit k = key k (F3 .. G5),
 * encoders by role (EN_SELECT .. EN_K4), MASTER 0..1023 */
static uint32_t web_btn_labels, web_key_mask;
EXPORT void web_buttons(uint32_t labels)
{
    uint32_t m = 0, b, old = fm1_in.buttons;
    web_btn_labels = labels;
    for (b = 0; b < NB; b++)
        if ((labels >> b) & 1u)
            m |= 1u << panel.btn[b];
    web_pressed |= m & ~old;
    web_released |= old & ~m;
    fm1_in.buttons = m;
}
EXPORT void web_keys(uint32_t mask)
{
    uint32_t old = fm1_in.notes;
    mask &= (1u << 27) - 1u;
    web_key_mask = mask;
    web_notes_pressed |= mask & ~old;
    fm1_in.notes = mask;
}
EXPORT void web_enc(uint32_t role, int32_t n)
{
    if (role < NE)
        web_enc_steps[panel.enc[role] % 7u] += n * panel.dir[role];
}
EXPORT void web_master(uint32_t v) { web_master_adc = v > 1023u ? 1023u : v; }
/* a channel message from Web MIDI, as a USB-MIDI packet arrives (usb.c midi_enqueue): 0 = the ring was full */
EXPORT uint32_t web_midi(uint32_t status, uint32_t d1, uint32_t d2)
{
    if (status < 0x80u || status >= 0xF0u)
        return 1;
    return (uint32_t)midi_enqueue((status >> 4) | status << 8 | (d1 & 127u) << 16 | (d2 & 127u) << 24, 1);
}

/* FM6 voice bank in the browser (the tool's 4096-byte bank, or the web editor's 32-voice .syx):
 * the page writes the 32 x 128-byte records into the source buffer and a name, then
 * web_fm6_bank_load runs the firmware's own staged-bank flow (fm6_vbank.c
 * fvb_begin/write/end): committed to flash 0xE7000, fvb_boot installs it and
 * fm6_bank_changed adopts tracks on bank slots, so FM6 SLOT B1..B32 read it at
 * once. The page's sector store keeps 0xE7000, so the bank survives reloads.
 * rc 0 loaded, 2 crc, 4 flash, 5 transfer */
static uint8_t web_fm6_src[FM6_NBANK * FM6_PACKED];
static uint8_t web_fm6_name[12];
static uint8_t web_fm6_out[FM6_PACKED];
EXPORT uint8_t *web_fm6_bank_src(void) { return web_fm6_src; }
EXPORT uint8_t *web_fm6_bank_name(void) { return web_fm6_name; }
EXPORT uint32_t web_fm6_bank_load(void)
{
    uint32_t k, c = 0xFFFFFFFFu;
    if (fvb_begin())
        return 4;
    for (k = 0; k < FM6_NBANK; k++)
        if (fvb_write(k, web_fm6_src + k * FM6_PACKED))
            return 4;
    for (k = 0; k < FM6_NBANK; k++)            /* the editor's CRC: the records, in index order */
        c = st_crc32_add(c, web_fm6_src + k * FM6_PACKED, FM6_PACKED);
    return fvb_end(web_fm6_name, ~c);
}
/* test hook: the voice the bank at 0xE7000 holds for B k+1 (0 there, 1 none) */
EXPORT uint32_t web_fm6_voice(uint32_t k) { return fm6_bank_read(k, web_fm6_out); }
EXPORT uint8_t *web_fm6_voice_buf(void) { return web_fm6_out; }

/* the LEDs: bit b = the button labelled b lit (bit 14: PLAY's green), keys bit k; the dim glow and the breath alike */
static uint32_t led_on(const uint8_t *l, uint32_t id)
{
    uint32_t c, r;
    for (c = 0; c < FM1_NCOL; c++)
        for (r = 1; r < 5u; r++)
            if (FM1_KEYMAP[r][c] == (int8_t)id)
                return (l[c] >> r) & 1u;
    return 0;
}
static uint32_t led_buttons(const uint8_t *l)
{
    uint32_t b, m = 0;
    for (b = 0; b < NB; b++)
        m |= led_on(l, panel.btn[b]) << b;
    return m;
}
static uint32_t led_keys(const uint8_t *l)
{
    uint32_t k, m = 0;
    for (k = 0; k < 27u; k++)
        m |= led_on(l, 14u + k) << k;
    return m;
}
EXPORT uint32_t web_lit_buttons(void)
{
    return led_buttons(fm1_led) | ((fm1_led[LED_PLAY_GREEN >> 3] >> (LED_PLAY_GREEN & 7u)) & 1u) << 14;
}
EXPORT uint32_t web_lit_keys(void) { return led_keys(fm1_led); }
EXPORT uint32_t web_dim_buttons(void) { return led_buttons(fm1_led_dim); }
EXPORT uint32_t web_dim_keys(void) { return led_keys(fm1_led_dim); }
EXPORT uint32_t web_dim_level(void) { return web_dim_lo; }
EXPORT uint32_t web_breath_buttons(void) { return led_buttons(fm1_led_breath); }   /* #119: dark .. ~60 % of lit */
EXPORT uint32_t web_breath_keys(void) { return led_keys(fm1_led_breath); }
EXPORT uint32_t web_mid_keys(void) { return led_keys(fm1_led_mid); }   /* the DRUM grid's beats: a steady mid level */
/* the power-on sweep (or 1.2's idle animation) running: each LED's level now (hal/fm1_led_anim.h: 0..64 /64 of lit, | 0x80 the glow under
 * it), 0..13 the buttons by label, 14..40 the keys F3..G5; 0 when it is not */
EXPORT uint8_t *web_anim_levels(void)
{
    static uint8_t lv[FM1_ANIM_NBTN + FM1_ANIM_NKEY];
    uint32_t f = web_anim_frame(), i;
    if (!fm1_led_anim_on())
        return 0;
    for (i = 0; i < FM1_ANIM_NBTN + FM1_ANIM_NKEY; i++)
        lv[i] = (uint8_t)(web_anim_idle ? fm1_idle_level : fm1_anim_level)(f, i < FM1_ANIM_NBTN ? (i < NB ? panel.btn[i] : i) : i,
                                                                          web_anim_glow);
    return lv;
}

/* for the test and the bench (web/emu/emu_test.mjs), a heavy song straight into the tracks (as hostsim's
 * renders set them): T1 FM6 PAD, T2 PHYS DRONE STRING (SYMP), T3 GRAIN CLOUD PAD, 4-note chords on all 16
 * steps, held; T4 DRUM, kick snare and hats. PLAY is the page's (or the test's) to press */
EXPORT void web_test_heavy(void)
{
    static const uint8_t ENG[3][2] = {{12, 4}, {ENGI_PHYS, 7}, {8, 0}};
    static const uint8_t CH[4][4] = {{48, 55, 60, 64}, {45, 52, 57, 60}, {41, 48, 53, 57}, {43, 50, 55, 59}};
    uint32_t p, i;
    for (p = 0; p < 3u; p++) {
        track_t *t = &trk[p];
        host_preset(t, ENG[p][0], ENG[p][1]);
        t->p[P_VOICE] = V_POLY;
        t->p[P_SUS] = 127;
        for (i = 0; i < 16u; i++) {
            uint8_t n[4], k;
            for (k = 0; k < 4u; k++)
                n[k] = (uint8_t)(CH[i / 4u][k] + 12u * p);
            put_step(t, i, 4, n, ST_NOTE, 0);
        }
    }
    host_drums(&trk[3]);
    for (i = 0; i < 16u; i++) {
        uint8_t n[4];
        uint32_t k = 0;
        if (i % 4u == 0u)
            n[k++] = 36;
        if (i == 4u || i == 12u)
            n[k++] = 38;
        n[k++] = i % 2u ? 42 : 46;
        put_step(&trk[3], i, k, n, ST_NOTE, 0);
    }
    ui.force = 1;
}

EXPORT uint32_t web_test_user_preset(uint32_t i) { return (uint32_t)up_used(i); }

EXPORT uint16_t *web_screen(void) { return web_fb; }
EXPORT struct web_card_s *web_cards(void) { return web_card; }   /* 4 x 56 bytes: label 16, val 16, unit 12, ratio, dim, gen */
EXPORT int32_t web_cards_gen(void) { return web_card_gen; }
EXPORT uint32_t web_screen_draws(void) { return web_draws; }

/* ARBI: the Stream Deck VISUALIZER dial strips: 240 x 120 (the page scales them to the strip's 200 x 100), drawn with
 * the firmware's own graphs (ui_graph.c) in the current style's colours, between main-loop passes (worklet publish):
 *   0 SCOPE (the output's waveform)  1 OSC (the waveform, two of its cycles)  2 SPECTRUM  3 LFO (the track's LFO)
 *   4 ORBIT (HOME ORBIT's field)  5 MPE (the fingers: note, GLIDE, PRESS, SLIDE) */
#define VIS_W 240u
#define VIS_H 120u
#define VIS_N 6u
static const char *const VIS_NAME[VIS_N] = {"SCOPE", "OSC", "SPECTRUM", "LFO", "ORBIT", "MPE"};
static uint16_t web_vis[VIS_W * VIS_H];
static float vis_spec[48];
static void vis_osc(uint16_t c)                       /* two cycles of the output, from its rising zero crossings */
{
    static int16_t sn[SCOPE_N];
    uint32_t w = scope_w, i, a0 = 0, a1 = 0, a2 = 0, k = 0;
    int32_t cy = (int32_t)cv_h / 2 + 6, py = cy, x, peak = 1500, amp = (int32_t)cv_h / 2 - 16;
    for (i = 0; i < SCOPE_N; i++) {
        sn[i] = scope_buf[(w + i) & (SCOPE_N - 1u)];
        if (sn[i] > peak) peak = sn[i]; else if (-sn[i] > peak) peak = -sn[i];
    }
    for (i = 1; i < SCOPE_N && k < 3u; i++)
        if (sn[i - 1] < 0 && sn[i] >= 0) {
            if (k == 0u) a0 = i; else if (k == 1u) a1 = i; else a2 = i;
            k++;
        }
    if (k < 3u || a2 - a0 < 8u) {                     /* no pitch found: the plain scope */
        graph_scope(c);
        return;
    }
    (void)a1;
    cv_rect(PANEL_X0, cy, PANEL_W, 1, T_RAISE);
    for (x = 0; x < PANEL_W; x++) {
        uint32_t f = (a2 - a0) * (uint32_t)x * 256u / PANEL_W, j = a0 + f / 256u;
        int32_t v = j + 1u < SCOPE_N ? (sn[j] * (int32_t)(256u - f % 256u) + sn[j + 1u] * (int32_t)(f % 256u)) / 256 : sn[j];
        int32_t y = cy - v * amp / peak;
        if (x)
            cv_line_t(PANEL_X0 - 1 + x, py, PANEL_X0 + x, y, c, 2);
        py = y;
    }
}
static void vis_spectrum(uint16_t c)                  /* 48 bars, 40 Hz .. 16 kHz on a log scale, -60 .. 0 dB */
{
    static float win[SCOPE_N];
    static int init;
    uint32_t w = scope_w, i, b;
    const int32_t x0 = 12, bw = 4, gap = 1, base = (int32_t)cv_h - 8, top = 22;
    if (!init) {
        for (i = 0; i < SCOPE_N; i++)
            win[i] = 0.5f - 0.5f * __builtin_cosf(6.2831853f * (float)i / (float)(SCOPE_N - 1u));
        init = 1;
    }
    for (b = 0; b < 48u; b++) {
        float f = 40.0f * __builtin_powf(400.0f, (float)b / 47.0f), cw = 2.0f * __builtin_cosf(6.2831853f * f / (float)FS);
        float s0, s1 = 0, s2 = 0, m, db;
        for (i = 0; i < SCOPE_N; i++) {               /* Goertzel at f */
            s0 = (float)scope_buf[(w + i) & (SCOPE_N - 1u)] * win[i] + cw * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        m = s1 * s1 + s2 * s2 - cw * s1 * s2;
        db = 10.0f * __builtin_log10f(m > 1.0f ? m : 1.0f) - 10.0f * __builtin_log10f(8.0e12f);   /* 0 dB: about full scale */
        db = db < -60.0f ? 0.0f : db > 0.0f ? 1.0f : (db + 60.0f) / 60.0f;
        vis_spec[b] = db > vis_spec[b] ? db : vis_spec[b] * 0.82f + db * 0.18f;   /* up at once, down slowly */
    }
    cv_rect(x0, base, 48 * (bw + gap), 1, T_RAISE);
    for (b = 0; b < 48u; b++) {
        int32_t h = (int32_t)(vis_spec[b] * (float)(base - top));
        if (h > 0)
            cv_rect(x0 + (int32_t)b * (bw + gap), base - h, bw, h, b < 16u ? c : b < 32u ? UX_AMBER : T_TEXT);
    }
}
static void vis_mpe(void)                             /* the fingers sounding on the selected track, up to 4 */
{
    const track_t *t = TSEL;
    uint32_t i, n = 0;
    const int32_t rh = 24, y0 = 22;
    cv_text(96, 4, &AF_S, "GLIDE", T_MID);
    cv_text(156, 4, &AF_S, "PRESS", T_MID);
    cv_text(200, 4, &AF_S, "SLIDE", T_MID);
    for (i = 0; i < NVOICE && n < 4u; i++) {
        const voice_t *v = &t->v[i];
        int32_t y = y0 + (int32_t)n * rh, w, bend = 0, at = 0, sl = 64;
        char nb[6];
        if (!v->active || !v->gate)
            continue;
        if (v->mch < 16u) {
            bend = midi_ch[v->mch].bend;
            at = midi_ch[v->mch].at;
            sl = midi_ch[v->mch].cc74;
        }
        note_name(nb, v->note);
        cv_text(10, y + CAP_IN(M, 16), &AF_M, nb, T_TEXT);
        cv_rect(60, y + 3, 84, 12, T_RAISE);         /* GLIDE, from the centre */
        w = bend * 42 / 8192;
        if (w >= 0) cv_rect(102, y + 3, w ? w : 1, 12, T_ACCENT); else cv_rect(102 + w, y + 3, -w, 12, T_ACCENT);
        cv_rect(150, y + 3, 40, 12, T_RAISE);        /* PRESS */
        cv_rect(150, y + 3, at * 40 / 127, 12, UX_AMBER);
        cv_rect(196, y + 3, 36, 12, T_RAISE);        /* SLIDE, from the centre */
        w = (sl - 64) * 18 / 64;
        if (w >= 0) cv_rect(214, y + 3, w ? w : 1, 12, T_TEXT); else cv_rect(214 + w, y + 3, -w, 12, T_TEXT);
        n++;
    }
    if (!n)
        cv_text_in(0, 54, (int32_t)VIS_W, &AF_M, "PLAY A NOTE", T_MID, T_SURF);
}
EXPORT uint16_t *web_vis_draw(uint32_t mode)          /* -> web_vis, 240 x 120 (RGB565, bytes swapped) */
{
    const int32_t oy = cv_oy, mag = cv_mag, sc = cv_scroll, gh = graph_ht;
    const uint16_t c = ACC;
    mode %= VIS_N;
    cv_mag = 1; cv_scroll = 0; cv_oy = 0;
    cv_begin(VIS_W, VIS_H, T_BG);
    cv_rrect(3, 0, (int32_t)VIS_W - 6, (int32_t)VIS_H, 5, T_SURF, T_BG);
    cv_bg = T_SURF;
    if (mode == 0u) graph_scope(c);
    else if (mode == 1u) vis_osc(c);
    else if (mode == 2u) vis_spectrum(c);
    else if (mode == 3u) { graph_ht = 104; cv_oy = 10; graph_lfo(TSEL, c); cv_oy = 0; }
    else if (mode == 4u) {                            /* ORBIT: its own trails (the LCD's are kept apart: other height) */
        static __typeof__(orb) vorb;
        static uint32_t vframe;
        static uint8_t vlo = 48;
        __typeof__(orb) keep;
        const uint32_t kf = orb_frame;
        const uint8_t kl = orb_lo;
        memcpy(keep, orb, sizeof orb);
        memcpy(orb, vorb, sizeof orb); orb_frame = vframe; orb_lo = vlo;
        graph_orbit();
        memcpy(vorb, orb, sizeof orb); vframe = orb_frame; vlo = orb_lo;
        memcpy(orb, keep, sizeof orb); orb_frame = kf; orb_lo = kl;
    }
    else vis_mpe();
    cv_bg = T_SURF;
    if (mode != 4u && mode != 5u)
        cv_text(10, 4, &AF_S, VIS_NAME[mode], T_MID);
    memcpy(web_vis, cv_px, sizeof web_vis);
    cv_oy = oy; cv_mag = (uint8_t)mag; cv_scroll = (uint8_t)sc; graph_ht = gh;
    return web_vis;
}

/* ARBI: the Stream Deck "PRESET" dial strip, 200 x 100: the sound's category, its engine, its name and track, drawn
 * with the LCD's own fonts and BANNER colours (gfx.c canvas) into web_strip (RGB565, bytes swapped as web_screen).
 * Drawn between main-loop passes (worklet publish), only when what it shows changes. */
#define STRIP_W 200u
#define STRIP_H 100u
static uint16_t web_strip[STRIP_W * STRIP_H];
static uint32_t web_strip_sig, web_strip_n;
EXPORT uint16_t *web_strip_px(void) { return web_strip; }
static char web_pname[16];
EXPORT char *web_sound_name(void) { sound_name(TSEL, web_pname); return web_pname; }   /* ARBI: the PRESETS dial's name */
EXPORT uint32_t web_strip_draw(void)                  /* -> its generation (changes when it was drawn again) */
{
    char pn[16], tr[24], b[8];
    const track_t *t = TSEL;
    const engine_t *e = ENGINES[t->eng_req % NENGINES];
    uint32_t cat = track_cat(t) % CAT_N, u = user_of(t), sig;
    sound_name(t, pn);
    if (!pn[0])
        str_cpy(pn, e->name, sizeof pn);
    str_cpy(tr, "TR", sizeof tr);
    fmt_int(tr + 2, (int32_t)song.sel + 1);
    str_cpy(tr + str_len(tr), u < UP_SLOTS ? "  USER " : "  ", sizeof tr - str_len(tr));
    if (u < UP_SLOTS) {
        fmt_int(b, (int32_t)u + 1);
        str_cpy(tr + str_len(tr), b, sizeof tr - str_len(tr));
    }
    sig = str_hash(str_hash(str_hash(0x5A17u + cat * 131u + ux.style * 7u, pn), e->name), tr);
    if (sig == web_strip_sig && web_strip_n)
        return web_strip_n;
    web_strip_sig = sig;
    {
        const int32_t oy = cv_oy, mag = cv_mag, sc = cv_scroll;
        const uint16_t band = ST_BAN ? UX_BAND : T_BG, name = ST_BAN ? UX_NAME : T_TEXT;
        const char *cn = cat ? CAT_NAME[cat] : "SOUND";
        const aafont_t *nf = large_face_has(pn) && text_w(&AF_L, pn) <= (int32_t)STRIP_W - 16 ? &AF_L
                           : text_w(&AF_M, pn) <= (int32_t)STRIP_W - 16 ? &AF_M : &AF_S;
        const int32_t ch = nf == &AF_L ? AF_L_CAP_H : nf == &AF_M ? AF_M_CAP_H : AF_S_CAP_H;
        const int32_t cy = nf == &AF_L ? AF_L_CAP_Y : nf == &AF_M ? AF_M_CAP_Y : AF_S_CAP_Y;
        cv_oy = 0; cv_mag = 1; cv_scroll = 0;
        cv_begin(STRIP_W, STRIP_H, band);
        cv_text_fit(8, 8, &AF_M, cn, T_TEXT, band, 96);                  /* the category, as the LIST names it */
        cv_text_r((int32_t)STRIP_W - 8, 8, &AF_M, e->name, T_THEME, band); /* the engine, as the footer */
        cv_rect(8, 28, (int32_t)STRIP_W - 16, 1, ST_BAN ? UX_BANDLN : T_MID);
        if (nf == &AF_S)                                                  /* the sound's name, as big as fits */
            cv_free_text(8, 30 + HALF_UP(40 - ch) - cy, &AF_S, pn, name, band, (int32_t)STRIP_W - 16);
        else
            cv_text_on(((int32_t)STRIP_W - text_w(nf, pn)) / 2, 30 + HALF_UP(40 - ch) - cy, nf, pn, name, band);
        cv_text_fit(8, 78, &AF_S, tr, T_MID, band, (int32_t)STRIP_W - 16);   /* its track (and user slot) */
        if (ST_BAN) {                                                     /* the band's frame */
            cv_rect(0, 0, (int32_t)STRIP_W, 1, UX_BANDLN);
            cv_rect(0, (int32_t)STRIP_H - 1, (int32_t)STRIP_W, 1, UX_BANDLN);
            cv_rect(0, 0, 1, (int32_t)STRIP_H, UX_BANDLN);
            cv_rect((int32_t)STRIP_W - 1, 0, 1, (int32_t)STRIP_H, UX_BANDLN);
        }
        memcpy(web_strip, cv_px, sizeof web_strip);
        cv_oy = oy; cv_mag = (uint8_t)mag; cv_scroll = (uint8_t)sc;
    }
    return ++web_strip_n;
}
EXPORT uint32_t web_now_ms(void) { return fm1_ms; }
EXPORT uint32_t web_playing(void) { return song.playing; }
EXPORT uint32_t web_sample_rate(void) { return FS; }
