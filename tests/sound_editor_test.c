/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the sound editor's SOUND command (82, firmware/src/editor_sound.c) against a RAM NOR flash: the gesture
 * blocks and routes, SAVE in place (a factory sound into the sound store, a user preset into its own slot), reload,
 * FORGET, a full store, a power cycle, live, and the flash map (USR3 32 KiB, the store's two sectors). */
static unsigned char host_samples[3][0x14000];
#define SMP_USER_XIP(k) host_samples[k]
#define FELUCCA_OTA 1
#define FELUCCA_FLASH 0
#define FELUCCA_VERSION "TEST"
#define FELUCCA_CDC 1
#define main hostsim_main
#include "hostsim.c"
#undef main

static uint32_t host_progress = 1;
static uint8_t host_wire[4096];
static uint32_t host_wire_n;
static void host_drain(void)
{
    while (so_r != so_w) {
        uint32_t p = sx_out_q[so_r++ % SXQ], cin = p & 15u, i;
        uint32_t n = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : 1u;
        for (i = 0; i < n && host_wire_n < sizeof host_wire; i++)
            host_wire[host_wire_n++] = (uint8_t)(p >> (8u * (i + 1u)));
    }
}
static uint32_t ota_now_ms(void) { return fm1_ms; }
static void ota_idle(void) { host_drain(); fm1_ms++; }
static void fm1_wdt_feed(void)
{
    fm1_ms++;
    if (host_progress && transport_req == 2u) { seq_stop(); transport_req = 0; }
}
static void fm1_irq_off(void) {}
static void fm1_irq_on(void) {}
static int32_t fm1_enc_take(uint32_t e) { (void)e; return 0; }
static void lcd_sync(void) {}
static void lcd_power(uint32_t s) { (void)s; }
static void lcd_wake_now(void) {}
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *p)
{ (void)x; (void)y; (void)w; (void)h; (void)p; }
#include "../firmware/src/gfx.c"
#include "../firmware/src/panel.c"
#include "../firmware/src/ui.c"
#include "../firmware/src/menu_items.c"
static void panel_setup(void) {}
#include "../firmware/src/upreset.c"
#include "../firmware/src/project.c"

static uint32_t flash_ok = 1;
static void audio_silence(void) {}
static void fl_inval(uint32_t off, uint32_t n) { (void)off; (void)n; }
static uint8_t *host_flash_ptr(uint32_t off) { return &host_samples[0][0] + off - SMP_USER_BASE; }
static int fl_erase4k(uint32_t off, uint32_t *took) { memset(host_flash_ptr(off), 0xFF, 4096); *took = 0; return 0; }
static int fl_write(uint32_t off, const void *p, uint32_t n) { memcpy(host_flash_ptr(off), p, n); return 0; }
static uint8_t nor[0x100000];                        /* the storage objects' flash (st_*), NOR rules */
static uint32_t nor_erases, nor_fail;
static int st_read(uint32_t off, void *p, uint32_t n) { memcpy(p, nor + off, n); return 0; }
static int st_erase(uint32_t off)
{
    if (nor_fail) return -8;
    nor_erases++;
    memset(nor + off, 0xFF, 4096);
    return 0;
}
static int st_prog(uint32_t off, const void *p, uint32_t n)
{
    const uint8_t *s = p;
    uint32_t i;
    if (nor_fail) return -9;
    for (i = 0; i < n; i++) nor[off + i] &= s[i];
    return 0;
}
#include "../firmware/src/storage.c"
#include "../firmware/src/editor.c"

#ifndef SOUND_BRIDGE_NAME
#define SOUND_BRIDGE_NAME "sound editor"
#endif
static int check(const char *what, int ok)
{
    printf("%s: %-80s %s\n", SOUND_BRIDGE_NAME, what, ok ? "ok" : "FAIL");
    return !ok;
}
static void reset(void)
{
    uint32_t t, i;
    memset(&song, 0, sizeof song); memset(trk, 0, sizeof trk);
    memset(&chain, 0, sizeof chain); chain_defaults(&chain_config);
    memset(&ed_w, 0, sizeof ed_w); memset(&ui, 0, sizeof ui);
    memset(&favorites, 0, sizeof favorites); memset(&settings, 0, sizeof settings); settings_init();
    memset(proj_slot, 0, sizeof proj_slot); memset(up_bank, 0, sizeof up_bank);
    memset(gest_tab, 0, sizeof gest_tab); memset(gest_rt, 0, sizeof gest_rt);
    memset(mpe_gest, 0, sizeof mpe_gest); memset(mpe_gest_glob, 0, sizeof mpe_gest_glob);
    memset(mpe_rt, 0, sizeof mpe_rt); memset(mpe_ra, 0, sizeof mpe_ra);
    host_progress = 1; host_wire_n = 0;
    transport_req = panic_req = 0; sx_ready = sx_collect = sx_busy = 0;
    so_r = so_w = mi_r = mi_w = 0; midi_in_overflow = 0; usb.config = 1;
    for (i = 0; i < G_COUNT; i++) song.g[i] = GP[i].def;
    for (t = 0; t < NTRK; t++) {
        track_defaults(&trk[t]); set_engine_of(&trk[t], 0); apply_preset_to(&trk[t], 0);
        trk[t].engine = trk[t].eng_req; track_defaults_steps(&trk[t]);
    }
}
static uint32_t request(uint32_t cmd, const uint8_t *a, uint32_t n)
{
    uint32_t i;
    host_wire_n = 0; ota_frame_done();
    sysex_byte(0xF0); sysex_byte(ED_HDR0); sysex_byte(ED_HDR1); sysex_byte(ED_HDR2); sysex_byte((uint8_t)cmd);
    for (i = 0; i < n; i++) sysex_byte(a[i]);
    sysex_byte(0xF7); ed_service(); host_drain();
    return host_wire_n;
}
static uint32_t sound(uint32_t op) { uint8_t a[1] = {(uint8_t)op}; return request(ED_SOUND, a, 1); }
/* the reply's fields: [5] op [6] rc [7] track [8] engine [9] preset [10] user [11] flags [12..40] sound [41..69] global
 * [70..74] routes [75..84] amounts [85] bend [86] slide src [87] press src, the name, SOV_N, GEST_TAB_N */
#define R_RC 6
#define R_ENG 8
#define R_PRE 9
#define R_USER 10
#define R_FLAGS 11
#define R_SND 12
#define R_GLOB 41
#define R_RT 70
#define R_RA 75
#define R_NAME 88
static void load_factory(uint32_t eng, uint32_t pre)
{
    uint8_t a[2] = {(uint8_t)eng, (uint8_t)pre};
    request(ED_PRESET, a, 2);
}

#ifndef SOUND_BRIDGE                                 /* (tests/sound_bridge.c: the harness only) */
int main(void)
{
    int bad = 0;
    uint32_t n, i, ok;
    track_t *t;
#if !FELUCCA_M1
    puts("sound editor test: skipped (a FELUCCA_M1=0 build: its checks use M1's sounds)");
    return 0;
#endif
    memset(nor, 0xFF, sizeof nor);
    reset();
    snd_store_boot();

    bad += check("flash map: USR3 is 32 KiB, the store is the two sectors below the recorded gestures",
                 SMP_USER_CAP(2) == 0x8000u && st_sector(OBJ_SNDOV, 0) == 0xD0000u && st_sector(OBJ_SNDOV, 1) == 0xD1000u &&
                 st_sector(OBJ_GEST0, 0) == 0xD2000u && SMP_USER_BASE + 2u * SMP_USER_SIZE + SMP_USER_CAP(2) == 0xD0000u &&
                 st_obj_ok(OBJ_SNDOV) && SOV_LEN <= ST_PAYLOAD_MAX);

    n = request(ED_INFO, 0, 0);
    n -= 3u;                                                   /* (ARBI: PANEL 84's 5A 01 01 last) */
    bad += check("INFO ends with 58 01 01 (SOUND 82), then 59 01 01 (TAKE 83), then 5A 01 01 (PANEL 84)",
                 host_wire[n - 1] == 0x5A && host_wire[n] == 1 && host_wire[n + 1] == 1 && (FELUCCA_ROLL ?
                 host_wire[n - 7] == 0x58 && host_wire[n - 6] == 1 && host_wire[n - 5] == 1 && host_wire[n - 4] == 0x59 &&
                 host_wire[n - 3] == 1 && host_wire[n - 2] == 1 :                        /* (ARBI: then TAKE 83's) */
                 host_wire[n - 4] == 0x58 && host_wire[n - 3] == 1 && host_wire[n - 2] == 1));
    n += 3u;

    load_factory(ENGI_M1, 9);
    t = TSEL;
    n = sound(0);
    bad += check("query: op 0, rc 0, the selected track's M1 preset 9, factory, nothing saved, its name, the store sizes",
                 host_wire[5] == 0 && host_wire[R_RC] == 0 && host_wire[R_ENG] == ENGI_M1 && host_wire[R_PRE] == 9 &&
                 host_wire[R_USER] == 0 && host_wire[R_FLAGS] == 0 &&
                 !strcmp((const char *)host_wire + R_NAME, ENG_M1.presets[9].name) &&
                 host_wire[n - 3] == SOV_N && host_wire[n - 2] == GEST_TAB_N && host_wire[n - 1] == 0xF7);

    {   /* op 1: the sound's own PRESS curve (START 8 %, P1 48, P2 82, END 100) and PRESS LEVEL DEPTH 3 */
        uint8_t a[30] = {1};
        a[1 + 4 * GEST_PRESS + GK_START] = 4 + 51;
        a[1 + 4 * GEST_PRESS + GK_P1] = 24 + 1;
        a[1 + 4 * GEST_PRESS + GK_P2] = 41 + 1;
        a[1 + 4 * GEST_PRESS + GK_END] = 50 + 1;
        a[1 + GEST_FLAGS] = 1u << GEST_PRESS;
        a[1 + GEST_FLAGS + 1 + GD_PRESS_LVL] = 3;
        a[1 + GEST_FLAGS + 1 + GD_STRIKE_ATK] = 9;     /* (past GD_MAX: 7) */
        request(ED_SOUND, a, 30);
        bad += check("op 1 sets the sound's curve block: PRESS its own curve and DEPTH (a field past 7 clamped)",
                     gest_own(0, GEST_PRESS) && gest_get(mpe_gest[0], GEST_PRESS, GK_START) == 4 &&
                     gest_get(mpe_gest[0], GEST_PRESS, GK_P1) == 24 && gd_get(mpe_gest[0], GD_PRESS_LVL) == 3 &&
                     gd_get(mpe_gest[0], GD_STRIKE_ATK) == 7 && host_wire[R_SND + 4 * GEST_PRESS + GK_P1] == 25 &&
                     host_wire[R_SND + GEST_FLAGS] == 1u << GEST_PRESS && host_wire[R_SND + GEST_FLAGS + 1 + GD_PRESS_LVL] == 3);
        a[0] = 1;
        a[1 + 4 * GEST_PRESS + GK_START] = 120;      /* (out of range: the default) */
        request(ED_SOUND, a, 30);
        bad += check("  .. a curve byte out of range reads as the default", gest_get(mpe_gest[0], GEST_PRESS, GK_START) == 0);
        a[0] = 3;
        a[1 + 4 * GEST_PRESS + GK_START] = 51;
        request(ED_SOUND, a, 30);
        bad += check("op 3 sets the GLOBAL block (the sound's stays)", gd_get(mpe_gest_glob, GD_PRESS_LVL) == 3 &&
                     host_wire[R_GLOB + GEST_FLAGS + 1 + GD_PRESS_LVL] == 3);
        request(ED_SOUND, a, 29);
        bad += check("  .. a short block: rc 1, nothing changes", host_wire[R_RC] == 1);
    }
    {   /* op 2: routes */
        uint8_t a[16] = {2, GRT_DEF, GRT_OFF, GRT_DST + 2, GRT_MAX + 5, GRT_DST};
        int32_t v[5] = {150, 40, 90, 10, -70};
        for (i = 0; i < 5; i++) { uint32_t u = (uint32_t)(v[i] + 8192); a[6 + 2 * i] = u & 127; a[7 + 2 * i] = u >> 7; }
        request(ED_SOUND, a, 16);
        bad += check("op 2 sets the routes: DEFAULT 0..200 % (+-100), OFF 0, a destination +-64, a bad one DEFAULT",
                     mpe_rt[0][0] == GRT_DEF && mpe_ra[0][0] == 100 && mpe_rt[0][1] == GRT_OFF && mpe_ra[0][1] == 0 &&
                     mpe_rt[0][2] == GRT_DST + 2 && mpe_ra[0][2] == 64 && mpe_rt[0][3] == GRT_DEF && mpe_ra[0][3] == 10 &&
                     mpe_ra[0][4] == -64 && host_wire[R_RT + 2] == GRT_DST + 2 &&
                     (int32_t)(host_wire[R_RA + 4] | host_wire[R_RA + 5] << 7) - 8192 == 64);
    }

    /* SAVE in place, a factory sound */
    t->p[P_E0] = 77; t->p[P_E5] = 99; t->p[P_ATK] = 33; t->p[P_LEVEL] = 50;
    nor_erases = 0;
    sound(4);
    bad += check("op 4 SAVE in place (factory): rc 0, the store written once, flags: edits + gestures kept",
                 host_wire[R_RC] == 0 && nor_erases == 1 && host_wire[R_FLAGS] == 3 && sov_find(ENGI_M1, 9) >= 0 &&
                 gest_tab_find(ENGI_M1, 9, 0) >= 0);
    load_factory(ENGI_M1, 3);
    bad += check("another factory sound: its own values, nothing saved for it", t->p[P_E0] == ENG_M1.presets[3].e[0] &&
                 (sound(0), host_wire[R_FLAGS] == 0));
    t->p[P_LEVEL] = 60;
    load_factory(ENGI_M1, 9);
    bad += check("M1 9 again: the saved SHAPE, FOLD, ATTACK; the track's LEVEL stays the track's (60)",
                 t->p[P_E0] == 77 && t->p[P_E5] == 99 && t->p[P_ATK] == 33 && t->p[P_LEVEL] == 60);
    bad += check("  .. and its gestures and routes as saved",
                 gest_own(0, GEST_PRESS) && gd_get(mpe_gest[0], GD_PRESS_LVL) == 3 && mpe_rt[0][2] == GRT_DST + 2 &&
                 mpe_ra[0][0] == 100);

    t->p[P_E0] = 10;
    sound(5);
    bad += check("op 5 reload: the unsaved edit gone, the saved sound back", host_wire[R_RC] == 0 && t->p[P_E0] == 77);

    snd_store_boot();                                 /* a power cycle: the index from flash */
    load_factory(ENGI_M1, 0);
    load_factory(ENGI_M1, 9);
    bad += check("power cycle: the store read back from flash, M1 9 loads as saved", t->p[P_E0] == 77 && t->p[P_E5] == 99);
    {   /* a torn write (the new copy's commit record never lands) keeps the last good copy */
        t->p[P_E0] = 55;
        nor_fail = 1;
        sound(4);
        nor_fail = 0;
        ok = host_wire[R_RC] == 2;
        snd_store_boot();
        load_factory(ENGI_M1, 9);
        bad += check("a failed flash write: rc 2, the copy before still loads (SHAPE 77)", ok && t->p[P_E0] == 77);
    }

    n = sound(8);
    bad += check("op 8 lists the factory sounds saved in place: one, M1 9",
                 host_wire[5] == 8 && host_wire[7] == 1 && host_wire[8] == ENGI_M1 && host_wire[9] == 9 && n == 11);
    sound(6);
    bad += check("op 6 FORGET: rc 0, the factory sound again, nothing kept (flags 0)",
                 host_wire[R_RC] == 0 && t->p[P_E0] == ENG_M1.presets[9].e[0] && host_wire[R_FLAGS] == 0 &&
                 sov_find(ENGI_M1, 9) < 0 && gest_tab_find(ENGI_M1, 9, 0) < 0);

    {   /* a user preset: SAVE in place writes its own slot (name and category kept), nothing in the store */
        uint8_t a[16] = {4};
        load_factory(ENGI_M1, 2);
        memcpy(a + 1, "MYPAD", 6);
        request(ED_UP_STORE, a, 7);
        a[0] = 4;
        request(ED_UP_LOAD, a, 1);
        up_set_cat(up_rec(4), CAT_PAD);
        t->p[P_E1] = 111;
        sound(4);
        {
            int16_t v[P_COUNT];
            char nm[13];
            up_values(up_rec(4), v);
            up_name(4, nm);
            bad += check("user preset U05: SAVE in place rewrites slot U05 (MORPH 111, name MYPAD, PAD kept), store untouched",
                         host_wire[R_RC] == 0 && host_wire[R_USER] == 5 && v[P_E1] == 111 && !strcmp(nm, "MYPAD") &&
                         up_cat(4) == CAT_PAD && sov_find(ENGI_M1, 2) < 0 && !strcmp((const char *)host_wire + R_NAME, "MYPAD"));
        }
        for (i = 0, ok = 1; i < UP_SLOTS; i++) ok &= i == 4 || !up_used(i);
        bad += check("  .. no other user slot written", ok);
        sound(6);
        bad += check("  .. FORGET on a user preset: rc 1 (nothing to go back to)", host_wire[R_RC] == 1);
    }

    {   /* the store holds SOV_N sounds: the next one is refused (rc 5), the ones before stay */
        uint32_t e = 0, p = 0, k = 0, last_rc = 0;
        for (e = 0; e < NENGINES && k <= SOV_N; e++) {
            const engine_t *en = ENGINES[e];
            if (!eng_avail(e) || e == ENGI_DIGITAL || e == ENGI_SAMPLE || e == ENGI_DRUM) continue;
            for (p = 0; p < en->npresets && k <= SOV_N; p++) {
                load_factory(e, p);
                if (t->eng_req != e || t->preset != p || t->user) continue;
                memset(gest_tab, 0, sizeof gest_tab);   /* (the gesture table has its own limit, 32) */
                sound(4);
                last_rc = host_wire[R_RC];
                k++;
            }
        }
        bad += check("SOV_N + 1 factory sounds: the last refused with rc 5 (STORE FULL)", k == SOV_N + 1u && last_rc == 5);
    }

    n = sound(7);
    bad += check("op 7 live: 7, 0, then 5 x (has, x v14, y v14)", host_wire[5] == 7 && n == 5u + 2u + 25u + 1u);
    {
        uint8_t a[3] = {9, 0, 0};
        request(ED_SOUND, a, 1);
        bad += check("an unknown op: rc 1", host_wire[R_RC] == 1);
    }
    printf(bad ? "SOUND EDITOR TEST FAILED\n" : "sound editor test passed\n");
    return bad != 0;
}
#endif
