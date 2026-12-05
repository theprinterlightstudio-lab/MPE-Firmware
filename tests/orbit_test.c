/* SPDX-License-Identifier: GPL-3.0-only
 * ARBI MPE 1: MENU > DISPLAY > HOME ORBIT 25 / 49, FULL 25 / 49 (ui_graph.c graph_orbit, orb_full; ui_draw.c), the
 * visualizer: its menu values, the keyboard surface drawn when nothing sounds (no scope), a finger's place (pitch + GLIDE
 * across the keys, SLIDE up, PRESS its size), the field following the fingers by octaves, the trail fading after the note,
 * FULL over the cards and the normal HOME back for a moment after a knob.
 * With a directory argument: PPM previews (the tall panel, the LARGE strip, FULL). */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

#define FIELD RGB(24, 24, 24)
static void orb_reset(uint32_t view)
{
    ui_power_on();
    song.playing = 0;
    song.g[G_ROUTE] = ROUTE_MPE;
    memset(midi_ch, 0, sizeof midi_ch);
    memset(trk[0].v, 0, sizeof trk[0].v);
    memset(trk[1].v, 0, sizeof trk[1].v);
    memset(orb, 0, sizeof orb);
    orb_lo = 48;
    ui_home_view = (uint8_t)view;
}
static voice_t *orb_finger(uint32_t i, uint32_t note, uint32_t ch, int16_t bend, uint8_t at, uint8_t cc74)
{
    voice_t *v = &trk[0].v[i];
    v->active = v->gate = 1;
    v->note = (uint8_t)note;
    v->mch = (uint8_t)ch;
    midi_ch[ch].bend = bend;
    midi_ch[ch].at = at;
    midi_ch[ch].cc74 = cc74;
    return v;
}
static void orb_draw(uint32_t h)
{
    ui.frame++;
    cv_begin(240, h, T_BG);
    cv_rrect(3, 0, 234, h, 5, T_SURF, T_BG);
    cv_bg = T_SURF;
    cv_oy = 0;
    graph_orbit();
}
static uint16_t px(uint32_t x, uint32_t y) { return swap16(cv_px[y * cv_w + x]); }
static int surface(void)                              /* the keyboard surface, a row under the black keys */
{
    uint32_t x, n = 0;
    for (x = 0; x < 240u; x++)
        n += px(x, cv_h - 20u) == FIELD;
    return n > 60u;
}
static void orb_ppm(const char *dir, const char *name, const uint16_t *p, uint32_t w, uint32_t h)
{
    char path[512];
    uint32_t i;
    FILE *fp;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!(fp = fopen(path, "wb")))
        return;
    fprintf(fp, "P6\n%u %u\n255\n", (unsigned)w, (unsigned)h);
    for (i = 0; i < w * h; i++) {
        uint16_t c = p[i];
        fputc((c >> 11) * 255 / 31, fp);
        fputc(((c >> 5) & 63) * 255 / 63, fp);
        fputc((c & 31) * 255 / 31, fp);
    }
    fclose(fp);
}
static uint16_t full_px[240 * 240];

int main(int argc, char **argv)
{
    int bad = 0, ok;
    uint32_t i, n, x;
    voice_t *v;

    orb_reset(0);
    ok = menu_n(MI_HOME) == 7u && str_eq(menu_vname(MI_HOME, 3), "ORBIT 25") && str_eq(menu_vname(MI_HOME, 4), "ORBIT 49") &&
         str_eq(menu_vname(MI_HOME, 5), "FULL 25") && str_eq(menu_vname(MI_HOME, 6), "FULL 49") && !home_orbit();
    menu_put(MI_HOME, HV_ORBIT);
    ok &= ui_home_view == HV_ORBIT && home_orbit() && !home_tracks() && !orb_wide() && orb_span() == 24;
    menu_put(MI_HOME, HV_FULL49);
    ok &= home_orbit() && orb_wide() && orb_span() == 48 && !home_tracks();
    bad += check("orbit: MENU > DISPLAY > HOME ORBIT 25 / 49, FULL 25 / 49, none a tracks view", ok);

    orb_reset(HV_ORBIT);
    orb_draw(122);
    ok = surface();                                   /* the surface, not the scope's panel */
    for (n = 0, x = 5; x < 235; x++)
        n += px(x, 100) == RGB(8, 8, 8);              /* the white keys' gaps: 14 for 15 keys */
    ok &= n == 14u;
    orb_reset(HV_ORB49);
    orb_draw(122);
    for (n = 0, x = 5; x < 235; x++)
        n += px(x, 100) == RGB(8, 8, 8);
    ok &= n == 28u && surface();
    bad += check("orbit: nothing sounding draws the keyboard surface (15 white keys; 49: 29), not the scope", ok);

    orb_reset(HV_ORBIT);                              /* 25 keys, C3 .. C5 */
    v = orb_finger(0, 60, 1, 0, 127, 127);            /* C4, full press, slide at the top */
    orb_draw(122);
    i = orb[0].head;
    ok = orb[0].r[i] == 34u && orb[0].y[i] == 3u + 34u && orb[0].note == 60u && orb_lo == 48u;
    ok &= orb[0].x[i] == (uint32_t)orb_px(60 * 16) && orb_px(60 * 16) == 4 + (15 * orb_kw16() / 2 >> 4);   /* C4's key */
    ok &= px(orb[0].x[i], orb[0].y[i]) == orb_col(0);
    midi_ch[1].at = 32;                               /* a light press (a quarter): already half the size */
    orb_draw(122);
    ok &= orb[0].r[orb[0].head] >= 3u + (34u - 3u) / 2u;
    midi_ch[1].at = 127;
    bad += check("orbit: a finger on C4's key (the 8th white key of 15), SLIDE 127 at the top, PRESS 127 the largest, a quarter press half", ok);

    midi_ch[1].at = 0;
    midi_ch[1].cc74 = 0;
    midi_ch[1].bend = 8192 / 4;                       /* + 12 semitones: C5, the last key */
    orb_draw(122);
    i = orb[0].head;
    ok = orb[0].r[i] == 3u && orb[0].y[i] == 122u - 3u - 3u && orb[0].x[i] == (uint32_t)orb_px(72 * 16) &&
         orb_px(72 * 16) == 4 + (29 * orb_kw16() / 2 >> 4);
    midi_ch[1].bend = 8192 / 8;                       /* + 6 st: F#4, half way between the black key's centres */
    orb_draw(122);
    i = orb[0].head;
    ok &= orb[0].x[i] == (uint32_t)orb_px(66 * 16);
    bad += check("orbit: GLIDE moves it key by key (+12 st = C5, the last key), PRESS 0 the smallest, SLIDE 0 low", ok);

    v->gate = 0;                                      /* let go: the trail fades, the surface stays */
    for (n = 0; n < ORB_TR + 2u; n++)
        orb_draw(122);
    for (ok = 1, i = 0; i < ORB_TR; i++)
        ok &= orb[0].r[i] == 0u;
    bad += check("orbit: after the note its trail fades out; the surface stays (no scope)", ok && surface());

    orb_reset(HV_ORBIT);                              /* the field follows by octaves */
    orb_finger(0, 76, 1, 0, 64, 64);                  /* E5: past C5 */
    orb_draw(122);
    ok = orb_lo == 60u;
    trk[0].v[0].note = 40;                            /* E2 */
    orb_draw(122);
    ok &= orb_lo == 36u;
    bad += check("orbit: the 25 keys follow the fingers by octaves (E5: C4 .. C6; E2: C2 .. C4)", ok);

    orb_reset(HV_ORBIT);
    song.g[G_ROUTE] = ROUTE_SEL;                      /* not MPE: the keys' velocity up, the envelope as the size */
    v = orb_finger(0, 60, 1, 4000, 0, 0);
    v->mch = VOICE_MCH_NONE;
    v->vel = 127;
    v->env_out = 32767;
    orb_draw(62);
    i = orb[0].head;
    ok = orb[0].r[i] == 18u && orb[0].y[i] == 3u + 18u && orb[0].x[i] == (uint32_t)orb_px(60 * 16);
    bad += check("orbit: a voice from the keys (no MPE channel): velocity up, envelope as the size; the LARGE strip", ok);

    orb_reset(HV_ORB49);                              /* many fingers, sequencer parts too */
    for (i = 0; i < NVOICE; i++)
        orb_finger(i, 48 + i * 2u, 1 + i, 0, (uint8_t)(40 + i * 10u), 64);
    for (i = 0; i < 4u; i++) {
        trk[1].v[i].active = trk[1].v[i].gate = 1;
        trk[1].v[i].note = (uint8_t)(50 + i * 7u);
        trk[1].v[i].mch = VOICE_MCH_NONE;
        trk[1].v[i].vel = 90;
        trk[1].v[i].env_out = 20000;
    }
    for (n = 0; n < 12u; n++)
        orb_draw(122);
    bad += check("orbit: 12 voices on two parts, 49 keys", orb_lo <= 48u && orb[NVOICE].r[orb[NVOICE].head] != 0u);

    orb_reset(HV_FULL);                               /* FULL: over the cards; a knob: the normal HOME a moment */
    ui.home = 1;
    ui.force = 1;
    orb_finger(0, 60, 1, 0, 100, 80);
    orb_touch = fm1_ms - ORB_PEEK_MS;
    frame();
    ok = orb_was == 1u && orb_full_now();
    frame();
    turn(EN_K1, 1);
    frame();
    ok &= orb_was == 0u && !orb_full_now();
    frames(ORB_PEEK_MS + 200u);
    ok &= orb_was == 1u;
    ui_home_view = HV_ORBIT;
    frame();
    ok &= orb_was == 0u;
    bad += check("orbit: FULL over the cards; a knob brings the normal HOME back for 3 s; ORBIT 25 never full", ok);

    if (argc > 1) {                                   /* previews: three fingers gliding, with trails */
        static const uint8_t NT[3] = {48, 55, 64}, PR[3] = {120, 80, 45}, SL[3] = {20, 100, 60};
        static uint16_t img[240 * 124];
        uint32_t hh, s;
        for (hh = 0; hh < 3u; hh++) {
            uint32_t H = hh == 0u ? 122u : hh == 1u ? 62u : ORB_FULL_H, part;
            orb_reset(hh == 2u ? HV_FULL : HV_ORBIT);
            ui_style = ST_BANNER;
            style_apply();
            for (s = 0; s < 8u; s++) {
                for (i = 0; i < 3u; i++)
                    orb_finger(i, NT[i], 1 + i, (int16_t)((int32_t)s * (i == 1u ? -60 : i ? 90 : 20)),
                               PR[i], (uint8_t)(SL[i] + s * (i == 0u ? 4u : i == 2u ? 3u : 0u)));
                if (hh < 2u)
                    orb_draw(H);
                else {
                    ui.frame += 2u;
                    orb_update(ORB_FULL_H, ORB_FULL_R);
                }
            }
            if (hh < 2u) {
                for (i = 0; i < cv_w * cv_h; i++) img[i] = swap16(cv_px[i]);
                orb_ppm(argv[1], hh ? "orbit_strip.ppm" : "orbit_panel.ppm", img, 240, H);
            } else
                for (part = 0; part < 2u; part++) {   /* FULL in its two halves */
                    int32_t y0 = part ? ORB_FULL_H / 2 : 0, h = part ? ORB_FULL_H - ORB_FULL_H / 2 : ORB_FULL_H / 2;
                    cv_begin(240, (uint32_t)h, T_BG);
                    cv_oy = -y0;
                    cv_rrect(3, 0, 234, ORB_FULL_H, 5, T_SURF, T_BG);
                    cv_bg = RGB(24, 24, 24);
                    orb_bg(ORB_FULL_H);
                    orb_paint(ORB_FULL_H, ORB_FULL_R, &AF_L);
                    cv_oy = 0;
                    for (i = 0; i < cv_w * cv_h; i++) full_px[(uint32_t)y0 * 240u + i] = swap16(cv_px[i]);
                }
        }
        orb_ppm(argv[1], "orbit_full.ppm", full_px, 240, ORB_FULL_H);
    }
    printf(bad ? "orbit tests FAILED\n" : "orbit tests passed\n");
    return bad != 0;
}
