/* SPDX-License-Identifier: GPL-3.0-only
 * ARBI MPE 1: gesture DEPTH (core.h GD_*), the dB level laws, PRESS's hold at release, the curve page's DEPTH row (OCT+)
 * and its live dot. The default (every field 0) must play exactly as before. */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

static int gd_page_at(const char *title)
{
    uint32_t i;
    for (i = 0; i < NPAGES && !str_eq(PAGES[i].title, title); i++)
        ;
    return (int)i;
}
static double db_of(int32_t g) { return g <= 0 ? -200.0 : 20.0 * log10((double)g / 32767.0); }

static int near_db(int32_t g, double want, double tol) { double d = db_of(g) - want; return d < tol && d > -tol; }

static void gd_reset(void)
{
    ui_power_on();
    song.playing = 0;
    song.g[G_ROUTE] = ROUTE_MPE;
    song.sel = 0;
    memset(mpe_gest, 0, sizeof mpe_gest);
    memset(mpe_gest_glob, 0, sizeof mpe_gest_glob);
    memset(mpe_rt, 0, sizeof mpe_rt);
    memset(mpe_ra, 0, sizeof mpe_ra);
    memset(mpe_own, 0, sizeof mpe_own);
    memset(mpe_hold, 0, sizeof mpe_hold);
    memset(mpe_held, 0, sizeof mpe_held);
    memset(midi_ch, 0, sizeof midi_ch);
    memset(gest_last_vel, 0, sizeof gest_last_vel);
    gest_row = 0;
}

/* the amplitude mpe_expr leaves on voice v of part 0 for channel pressure at (gate as given), from full */
static int32_t press_amp(voice_t *v, uint32_t at, uint32_t gate)
{
    vmod_t m;
    memset(&m, 0, sizeof m);
    m.amp1 = 32767;
    midi_ch[v->mch].at = (uint8_t)at;
    v->gate = (uint8_t)gate;
    mpe_expr(v, &m, 0, 0);
    return m.amp1;
}

static int test_math(void)
{
    int bad = 0, ok;
    uint8_t b[GEST_BYTES];
    uint32_t f, i;
    ok = db_gain(0) == 32767 && near_db(db_gain(6 * 256), -6.0, 0.1) && near_db(db_gain(30 * 256), -30.0, 0.15) &&
         near_db(db_gain(42 * 256), -42.0, 0.2) && db_gain(200 * 256) == 0;
    for (i = 1; i < 60u * 256u; i += 37u)                 /* (never rising with more attenuation) */
        ok &= db_gain((int32_t)i) <= db_gain((int32_t)i - 1);
    bad += check("depth: db_gain is 2^(-dB / 6.02), monotonic, 0 past 90 dB", ok);

    memset(b, 0, sizeof b);
    ok = 1;
    for (f = 0; f < GD_N; f++)
        ok &= gd_get(b, f) == 0u;
    for (f = 0; f < GD_N; f++)
        gd_put(b, f, (f * 3u + 1u) % 8u);
    for (f = 0; f < GD_N; f++)
        ok &= gd_get(b, f) == (f * 3u + 1u) % 8u;
    for (i = 0; i < GEST_FLAGS; i++)
        ok &= b[i] == 0u;                                 /* (the curves untouched) */
    gd_put(b, GD_LIFT_REL, 99u);
    ok &= gd_get(b, GD_LIFT_REL) == GD_MAX && gd_get(b, GD_LIFT_BRT) == (6u * 3u + 1u) % 8u;
    for (i = GEST_DEPTH_AT; i < GEST_BYTES; i++)
        ok &= gest_byte_fit(i, b[i]) == b[i];             /* (the settings / user presets keep the bytes) */
    ok &= gest_byte_fit(GEST_FLAGS, 0xFFu) == 63u && gest_byte_fit(0, 200u) == 0u;
    bad += check("depth: 8 fields of 3 bits in bytes 21..23 round-trip, the curves untouched, the loaders keep them", ok);

    ok = gd_level(5, 32767) == 32767 && near_db(gd_level(5, 0), -30.0, 0.15) && near_db(gd_level(7, 0), -42.0, 0.2) &&
         near_db(gd_level(5, 16384), -15.0, 0.2);
    bad += check("depth: LEVEL 5 = 30 dB: 0 % -30 dB, half -15 dB, full 0 dB (equal steps in dB)", ok);
    return bad;
}

static int test_default_unchanged(void)
{
    int bad = 0, ok = 1;
    voice_t *v = &trk[0].v[0];
    uint32_t at, vel;
    gd_reset();
    memset(v, 0, sizeof *v);
    v->mch = 2;
    for (at = 0; at < 128u; at += 9u) {                   /* PRESS: 0.375 + 0.625 x, as always */
        int32_t want = mulq15(32767, mod_gain(MS_PRES, (int32_t)at * 258, MPE_PRES_AMP));
        ok &= press_amp(v, at, 1) == want && press_amp(v, at, 0) == want;
    }
    ok &= near_db(press_amp(v, 0, 1), -8.5, 0.1);
    for (vel = 1; vel < 128u; vel += 7u) {                /* STRIKE: linear */
        v->vel = (uint8_t)vel;
        ok &= mpe_vel_gain(v, 0) == (int32_t)vel * 258;
    }
    ok &= abs(mpe_rate_d(1000, 127, 3) - mpe_rate(1000, 127)) <= 1 && abs(mpe_rate_d(1000, 1, 3) - mpe_rate(1000, 1)) <= 1 &&
          mpe_rate_d(1000, 127, 1) == 1000;            /* (ATTACK 3 = the default's law; 1 = the part's ATK) */
    ok &= gd_bright(0, GD_PRESS_BRT, MPE_PRES_CUT) == MPE_PRES_CUT && gd_bright(0, GD_LIFT_BRT, MPE_LIFT_CUT) == MPE_LIFT_CUT;
    bad += check("depth: every field 0 (every sound before): PRESS 37.5 %..100 %, STRIKE linear, attack and brightness "
                 "exactly as before", ok);
    return bad;
}

static int test_levels(void)
{
    int bad = 0, ok;
    voice_t *v = &trk[0].v[0];
    uint32_t k;
    int32_t a;
    gd_reset();
    memset(v, 0, sizeof *v);
    v->mch = 3;
    gd_put(mpe_gest_glob, GD_PRESS_LVL, 5);              /* GLOBAL: PRESS LEVEL 30 dB */
    ok = near_db(press_amp(v, 0, 1), -30.0, 0.2) && press_amp(v, 127, 1) >= 32700 &&
         near_db(press_amp(v, 64, 1), -30.0 * 63.0 / 127.0, 0.5);
    bad += check("depth: PRESS LEVEL 30 dB: no pressure -30 dB, full 0 dB, half way about -15 dB", ok);

    for (k = 0; k < 10u; k++)                             /* held at 100 */
        press_amp(v, 100, 1);
    for (k = 0; k < 6u; k++)                              /* the finger lifting: the pressure falls to 0 fast */
        press_amp(v, 100u - 20u * k > 100u ? 0u : 100u - 20u * k, 1);
    press_amp(v, 0, 1);
    a = press_amp(v, 0, 0);                               /* note-off: the tail */
    ok = mpe_hold[0][0] >= 90u && a > press_amp(v, 0, 0) - 1 && near_db(a, -30.0 * (127.0 - mpe_hold[0][0]) / 127.0, 0.5);
    ok &= press_amp(v, 0, 0) == a;                        /* (the hold stays through the release) */
    press_amp(v, 10, 1);                                  /* a new note on the voice: its own pressure at once */
    ok &= mpe_hold[0][0] == 10u;
    bad += check("depth: PRESS LEVEL holds each voice's pressure at the note-off (the Seaboard's fall to 0 is not the "
                 "tail's level); a new note starts from its own", ok);

    gd_reset();
    memset(v, 0, sizeof *v);
    v->mch = 3;
    gd_put(mpe_gest_glob, GD_STRIKE_LVL, 4);              /* STRIKE LEVEL 24 dB */
    v->vel = 127;
    ok = mpe_vel_gain(v, 0) >= 32700;
    v->vel = 1;
    ok &= near_db(mpe_vel_gain(v, 0), -24.0, 0.4);
    v->mch = VOICE_MCH_NONE;                              /* (not an MPE voice: linear, as always) */
    ok &= mpe_vel_gain(v, 0) == 258;
    bad += check("depth: STRIKE LEVEL 24 dB: velocity 1 -24 dB, 127 full; a non-MPE voice as before", ok);

    gd_reset();
    gd_put(mpe_gest_glob, GD_PRESS_BRT, 1);
    gd_put(mpe_gest_glob, GD_LIFT_BRT, 7);
    gd_put(mpe_gest_glob, GD_STRIKE_BRT, 4);
    ok = gd_bright(0, GD_PRESS_BRT, MPE_PRES_CUT) == 0 && gd_bright(0, GD_LIFT_BRT, MPE_LIFT_CUT) == -60 &&
         gd_bright(0, GD_STRIKE_BRT, MPE_STRIKE_CUT) == 30 && gd_bright(0, GD_SLIDE_BRT, MPE_SLIDE_CUT) == 40;
    ok &= mpe_rate_d(960, 127, 7) > mpe_rate(960, 127) && mpe_rate_d(960, 1, 7) < mpe_rate(960, 1) &&
          mpe_rate_d(960, 1, 7) >= 240;
    bad += check("depth: BRIGHT 0..60 (LIFT darkens), ATTACK 7 wider than before both ways, at least a quarter speed", ok);

    gd_reset();                                           /* a sound's own curve carries its own DEPTH */
    gd_put(mpe_gest_glob, GD_PRESS_LVL, 2);
    ok = gest_depth(0, GD_PRESS_LVL) == 2u;
    mpe_gest[0][GEST_FLAGS] |= 1u << GEST_PRESS;
    ok &= gest_depth(0, GD_PRESS_LVL) == 0u && gest_depth(1, GD_PRESS_LVL) == 2u;
    bad += check("depth: a gesture's DEPTH comes from the same block as its curve (the sound's own, else GLOBAL's)", ok);
    return bad;
}

static int test_page(void)
{
    int bad = 0, ok;
    const char *lb, *u;
    char val[16];
    int32_t r, x;
    gd_reset();
    ui.home = 0; ui.page = (uint8_t)gd_page_at("PRESS"); page_entered(); ui.force = 1; frame();
    ok = gest_cur() == GEST_PRESS && !gest_row && (oct_leds() & OCT_BREATH);
    press(B_OCTUP);
    ok &= gest_row == 1u && song.octave == 0 && (oct_leds() & 1u) && !(oct_leds() & OCT_BREATH);
    ui.force = 1; frame();                                /* (drawn: the DEPTH row) */
    gest_card(0, &lb, val, &u, &r);
    ok &= str_eq(lb, "LEVEL") && str_eq(val, "STD");
    turn(EN_K1, 5);                                       /* the sound's own: 5 = 30 dB */
    gest_card(0, &lb, val, &u, &r);
    ok &= gest_own(0, GEST_PRESS) && gest_depth(0, GD_PRESS_LVL) == 5u && str_eq(val, "30") && str_eq(u, "DB") &&
          !gd_get(mpe_gest_glob, GD_PRESS_LVL);
    turn(EN_K2, 9);                                       /* BRIGHT to the top: 60 */
    gest_card(1, &lb, val, &u, &r);
    ok &= str_eq(lb, "BRIGHT") && str_eq(val, "60");
    turn(EN_K3, 3);                                       /* (PRESS has no third knob) */
    ok &= gest_depth(0, GD_PRESS_LVL) == 5u && gest_depth(0, GD_PRESS_BRT) == GD_MAX;
    ui.force = 1; frame();
    press(B_OCTDN);
    ok &= gest_row == 0u && song.octave == 0;
    bad += check("depth page: OCT+ opens PRESS's DEPTH row (LEVEL, BRIGHT), KNOB 1 / 2 set the sound's own, OCT- the "
                 "curve again; no octave change", ok);

    {   /* SAVE in place keeps the DEPTH with the curves; another sound GLOBAL; back: its DEPTH */
        memset(gest_tab, 0, sizeof gest_tab);
        apply_preset_to(&trk[0], 2);
        ui.home = 0; ui.page = (uint8_t)gd_page_at("PRESS"); page_entered(); frame();
        press(B_OCTUP);
        turn(EN_K1, 4);
        press(B_SAVE); frames(10);
        apply_preset_to(&trk[0], 3);
        ok = gest_depth(0, GD_PRESS_LVL) == 0u;
        apply_preset_to(&trk[0], 2);
        ok &= gest_depth(0, GD_PRESS_LVL) == 4u;
        bad += check("depth page: SAVE on the DEPTH row keeps it with the sound in place, its load brings it back", ok);
    }
    {   /* SELECT on ALL SOUNDS: the knobs edit GLOBAL's DEPTH */
        gd_reset();
        ui.home = 0; ui.page = (uint8_t)gd_page_at("STRIKE"); page_entered(); frame();
        turn(EN_SELECT, -1);                              /* ALL SOUNDS */
        press(B_OCTUP);
        turn(EN_K3, 7);
        ok = gest_all && gd_get(mpe_gest_glob, GD_STRIKE_ATK) == GD_MAX && !gest_own(0, GEST_STRIKE) && gest_dirty;
        gest_card(2, &lb, val, &u, &r);
        ok &= str_eq(lb, "ATTACK") && str_eq(val, "6");
        ui.force = 1; frame();
        bad += check("depth page: on ALL SOUNDS the DEPTH row edits GLOBAL's (every sound on GLOBAL)", ok);
    }
    {   /* GLIDE: BEND RNG */
        uint32_t was = mpe_bend;
        gd_reset();
        ui.home = 0; ui.page = (uint8_t)gd_page_at("GLIDE"); page_entered(); frame();
        press(B_OCTUP);
        turn(EN_K1, -2);
        gest_card(0, &lb, val, &u, &r);
        ok = mpe_bend == was - 2u && str_eq(lb, "BEND");
        turn(EN_K1, 2);
        ok &= mpe_bend == was;
        bad += check("depth page: GLIDE's DEPTH is BEND RNG (MENU > MIDI's)", ok);
    }
    {   /* the dot: the newest finger's pressure, the last strike */
        gd_reset();
        ui.home = 0; ui.page = (uint8_t)gd_page_at("PRESS"); page_entered(); frame();
        ok = !gest_live(GEST_PRESS, &x) && !gest_live(GEST_STRIKE, &x);
        glane_fing[0] = 5;                                /* channel 4's finger, down on part 1 */
        midi_ch[4].owned[0] = 1;
        midi_ch[4].at = 64;
        ok &= gest_live(GEST_PRESS, &x) && x == 64 * 258;
        {
            uint32_t s1 = gest_live_sig(GEST_PRESS);
            midi_ch[4].at = 70;
            ok &= gest_live_sig(GEST_PRESS) != s1;
        }
        ui.force = 1; frame();                            /* (drawn with the dot) */
        gest_last_vel[0] = 100;
        ok &= gest_live(GEST_STRIKE, &x) && x == 100 * 258;
        midi_ch[4].owned[0] = 0;
        ok &= !gest_live(GEST_PRESS, &x);
        glane_fing[0] = 0;
        bad += check("depth page: the curve shows the newest finger's value (a dot), the last strike on STRIKE", ok);
    }
    return bad;
}

int main(void)
{
    int bad = 0;
    bad += test_math();
    bad += test_default_unchanged();
    bad += test_levels();
    bad += test_page();
    if (bad) {
        printf("gesture depth tests: %d FAILED\n", bad);
        return 1;
    }
    printf("gesture depth tests passed\n");
    return 0;
}
