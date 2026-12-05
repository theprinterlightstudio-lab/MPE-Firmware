/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the CHORD BOX (firmware/src/chord_box.c; SCL > BOX: BOX TRK KEY SCALE) against the real keyboard, voice,
 * MIDI OUT, settings and screen code: the seven chords of a major and a minor key, SUS2 SUS4 DIM AUG 7TH and the 9th
 * (7TH + SUS2), their names and degrees; with BOX ON the keys F3..E4 play chords on BOX TRK only (a black key alone
 * silent, a black key pressed while a chord sounds changes it, its release leaves it), the keys from F4 play the
 * selected track as ever, a white key's release ends its chord (BOX turned OFF meanwhile too), MIDI OUT balanced on
 * BOX TRK's channel; OFF plays exactly as before; the page's knobs; the settings round trip; HOME's split panel (the
 * chord at the left, the Seaboard's visual at the right, the box's own chords left off it).
 * With a directory argument: PPM screens (HOME split, SCL > BOX). Run by tests/run_tests.sh. */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

static int gate_note(const track_t *t, uint32_t note)
{
    for (uint32_t i = 0; i < NVOICE; i++) if (t->v[i].active && t->v[i].gate && t->v[i].note == note) return 1;
    return 0;
}
static uint32_t ngated(const track_t *t)
{
    uint32_t i, n = 0;
    for (i = 0; i < NVOICE; i++) n += t->v[i].active && t->v[i].gate;
    return n;
}
static void reset(void)
{
    uint32_t i;
    ui_power_on();
    memset(kb_chn, 0, sizeof kb_chn);
    fm1_in.notes = kb_prev = 0; mo_w = mo_r = 0; usb.config = 1;
    for (i = 0; i < NTRK; i++) { trk[i].p[P_VOICE] = V_POLY; trk[i].p[P_CHRD] = 0; }
    cbox_on = 0; cbox_trk = 1; cbox_key = 0; cbox_min = 0;
    cbox_mods = 0; cbox_held = 0; cbox_deg = -1; cbox_n = 0; cbox_last.deg = 0xFF;
    song.sel = 0;
    events_block(CTL);
}
/* the chord's notes "a b c [d]" (0-terminated want) */
static int chord_is(uint32_t key, uint32_t minor, uint32_t deg, uint32_t mods, const uint8_t *want, const char *name, const char *dg)
{
    uint8_t out[CHORD_MAX];
    uint32_t root, nine, n, i;
    uint16_t mask;
    char b[12], d[6];
    int ok = 1;
    n = cbox_chord(key, minor, deg, mods, out, &root, &mask, &nine);
    for (i = 0; i < n; i++) ok &= want[i] == out[i];
    ok &= i == CHORD_MAX || !want[i];
    cbox_names(b, d, deg, root, mask, nine);
    ok &= str_eq(b, name) && str_eq(d, dg);
    if (!ok) {
        printf("  key %u %s deg %u mods %x:", key, minor ? "MIN" : "MAJ", deg, mods);
        for (i = 0; i < n; i++) printf(" %u", out[i]);
        printf("  %s %s (want %s %s)\n", b, d, name, dg);
    }
    return ok;
}
#define M(x) (1u << CB_##x)
#define K_SUS2 1u                                 /* keys from F3 (0) */
#define K_SUS4 3u
#define K_DIM 5u
#define K_AUG 8u
#define K_7TH 10u
static const uint8_t K_DEG[7] = {0, 2, 4, 6, 7, 9, 11};   /* the white keys F G A B C D E: I .. VII */

static int theory(void)
{
    int bad = 0;
    bad += check("C MAJ: I C E G, ii Dm, iii Em, IV F, V G, vi Am, vii Bdim (root octave 3)",
                 chord_is(0, 0, 0, 0, (const uint8_t[]){48, 52, 55, 0}, "C", "I") &&
                 chord_is(0, 0, 1, 0, (const uint8_t[]){50, 53, 57, 0}, "Dm", "ii") &&
                 chord_is(0, 0, 2, 0, (const uint8_t[]){52, 55, 59, 0}, "Em", "iii") &&
                 chord_is(0, 0, 3, 0, (const uint8_t[]){53, 57, 60, 0}, "F", "IV") &&
                 chord_is(0, 0, 4, 0, (const uint8_t[]){55, 59, 62, 0}, "G", "V") &&
                 chord_is(0, 0, 5, 0, (const uint8_t[]){57, 60, 64, 0}, "Am", "vi") &&
                 chord_is(0, 0, 6, 0, (const uint8_t[]){59, 62, 65, 0}, "Bdim", "vii"));
    bad += check("A MIN: i Am, ii Bdim, III C, iv Dm, v Em, VI F, VII G",
                 chord_is(9, 1, 0, 0, (const uint8_t[]){57, 60, 64, 0}, "Am", "i") &&
                 chord_is(9, 1, 1, 0, (const uint8_t[]){59, 62, 65, 0}, "Bdim", "ii") &&
                 chord_is(9, 1, 2, 0, (const uint8_t[]){60, 64, 67, 0}, "C", "III") &&
                 chord_is(9, 1, 3, 0, (const uint8_t[]){62, 65, 69, 0}, "Dm", "iv") &&
                 chord_is(9, 1, 4, 0, (const uint8_t[]){64, 67, 71, 0}, "Em", "v") &&
                 chord_is(9, 1, 5, 0, (const uint8_t[]){65, 69, 72, 0}, "F", "VI") &&
                 chord_is(9, 1, 6, 0, (const uint8_t[]){67, 71, 74, 0}, "G", "VII"));
    bad += check("SUS2 SUS4 DIM AUG on C", chord_is(0, 0, 0, M(SUS2), (const uint8_t[]){48, 50, 55, 0}, "Csus2", "I") &&
                 chord_is(0, 0, 0, M(SUS4), (const uint8_t[]){48, 53, 55, 0}, "Csus4", "I") &&
                 chord_is(0, 0, 0, M(DIM), (const uint8_t[]){48, 51, 54, 0}, "Cdim", "i") &&
                 chord_is(0, 0, 0, M(AUG), (const uint8_t[]){48, 52, 56, 0}, "Caug", "I"));
    bad += check("7TH: the key's own (Cmaj7, Dm7, G7, Bm7b5)",
                 chord_is(0, 0, 0, M(7TH), (const uint8_t[]){48, 52, 55, 59, 0}, "Cmaj7", "I") &&
                 chord_is(0, 0, 1, M(7TH), (const uint8_t[]){50, 53, 57, 60, 0}, "Dm7", "ii") &&
                 chord_is(0, 0, 4, M(7TH), (const uint8_t[]){55, 59, 62, 65, 0}, "G7", "V") &&
                 chord_is(0, 0, 6, M(7TH), (const uint8_t[]){59, 62, 65, 69, 0}, "Bm7b5", "vii"));
    bad += check("7TH + SUS2 = the 9th (1-3-7-9): Cmaj9, Dm9, G9", chord_is(0, 0, 0, M(7TH) | M(SUS2), (const uint8_t[]){48, 52, 59, 62, 0}, "Cmaj9", "I") &&
                 chord_is(0, 0, 1, M(7TH) | M(SUS2), (const uint8_t[]){50, 53, 60, 64, 0}, "Dm9", "ii") &&
                 chord_is(0, 0, 4, M(7TH) | M(SUS2), (const uint8_t[]){55, 59, 65, 69, 0}, "G9", "V"));
    bad += check("7TH on DIM / AUG / SUS4: the minor seventh (Cm7b5, C+7, C7sus4)",
                 chord_is(0, 0, 0, M(7TH) | M(DIM), (const uint8_t[]){48, 51, 54, 58, 0}, "Cm7b5", "i") &&
                 chord_is(0, 0, 0, M(7TH) | M(AUG), (const uint8_t[]){48, 52, 56, 58, 0}, "C+7", "I") &&
                 chord_is(0, 0, 0, M(7TH) | M(SUS4), (const uint8_t[]){48, 53, 55, 58, 0}, "C7sus4", "I"));
    bad += check("KEY F# MAJ: I F#, V C#", chord_is(6, 0, 0, 0, (const uint8_t[]){54, 58, 61, 0}, "F#", "I") &&
                 chord_is(6, 0, 4, 0, (const uint8_t[]){61, 65, 68, 0}, "C#", "V"));
    return bad;
}

static int keys(void)
{
    int bad = 0;
    track_t *box = &trk[1], *sel = &trk[0];
    uint32_t i, ons = 0, offs = 0, ch_ok = 1, mc;
    reset();
    key_down(K_DEG[4]);                           /* BOX OFF: C4 plays C4 on the selected track */
    bad += check("BOX OFF: the low keys play as ever", gate_note(sel, 60) && !ngated(box));
    key_up(K_DEG[4]);
    reset();
    cbox_on = 1;
    mc = trk_midi_ch(1);
    key_down(K_DEG[4]);                           /* the 5th white key: V = G B D on T2 */
    bad += check("BOX ON: a white key plays its chord on BOX TRK (V: G B D), nothing on the selected track",
                 gate_note(box, 55) && gate_note(box, 59) && gate_note(box, 62) && ngated(box) == 3u && !ngated(sel));
    key_down(K_7TH);
    bad += check("  7TH pressed while it sounds: G7 at once", ngated(box) == 4u && gate_note(box, 65));
    key_up(K_7TH);
    bad += check("  7TH let go: the chord stays", ngated(box) == 4u);
    key_down(14u);                                /* G4: a play key */
    bad += check("  a key from F4 plays the selected track (G4), the chord untouched", gate_note(sel, 67) && ngated(box) == 4u);
    key_up(14u);
    key_up(K_DEG[4]);
    bad += check("  the white key up: the chord ends", !ngated(box) && !ngated(sel));
    key_down(K_SUS2);
    bad += check("a black key alone: silent", !ngated(box) && !ngated(sel));
    key_down(K_7TH); key_down(K_DEG[0]);
    bad += check("SUS2 + 7TH held, then I: Cmaj9 (C E B D)", ngated(box) == 4u && gate_note(box, 48) && gate_note(box, 52) &&
                 gate_note(box, 59) && gate_note(box, 62));
    key_up(K_SUS2); key_up(K_7TH);
    key_down(K_DEG[1]);
    bad += check("a new white key replaces the chord (ii: Dm)", ngated(box) == 3u && gate_note(box, 50) && gate_note(box, 53) &&
                 gate_note(box, 57) && cbox_last.deg == 1u);
    cbox_on = 0;                                  /* BOX OFF while held: its release still ends the chord */
    key_up(K_DEG[1]);
    key_up(K_DEG[0]);
    bad += check("BOX turned OFF while held: the release still ends it, nothing hangs", !ngated(box) && !ngated(sel) && !cbox_held);
    for (i = mo_r; i < mo_w; i++) {
        uint32_t st = (midi_out_q[i % MQ] >> 8) & 0xFFu;
        ons += (st & 0xF0u) == 0x90u;
        offs += (st & 0xF0u) == 0x80u;
        if ((st & 0xF0u) == 0x90u || (st & 0xF0u) == 0x80u)
            ch_ok &= (st & 15u) == mc || (st & 15u) == trk_midi_ch(0);
    }
    bad += check("MIDI OUT: every note-on has its note-off, on BOX TRK's channel (or the play keys')", ons == offs && ons > 0u && ch_ok);
    reset();
    cbox_on = 1;
    cbox_trk = 2; cbox_key = 9; cbox_min = 1;
    key_down(K_DEG[0]);
    bad += check("TRK T3, KEY A MIN: i = Am on T3", ngated(&trk[2]) == 3u && gate_note(&trk[2], 57) && gate_note(&trk[2], 60) &&
                 gate_note(&trk[2], 64));
    key_up(K_DEG[0]);
    trk[2].p[P_VOICE] = V_MONO;
    key_down(K_DEG[0]);
    bad += check("a MONO box track plays the root", ngated(&trk[2]) == 1u && gate_note(&trk[2], 57));
    key_up(K_DEG[0]);
    bad += check("  and its release ends it", !ngated(&trk[2]));
    return bad;
}

static int page(const char *dir)
{
    int bad = 0, ok;
    persist_t p;
    reset();
    go_page(GR_CBOX);
    ok = str_eq(cur_page()->title, "BOX") && cur_page()->fam == FAM_SCL;
    turn(EN_K1, 1);
    turn(EN_K2, 1);
    turn(EN_K3, 1); turn(EN_K3, 1);
    turn(EN_K4, 1);
    ok &= cbox_on && cbox_trk == 2u && cbox_key == 2u && cbox_min;
    turn(EN_K3, -1); turn(EN_K3, -1); turn(EN_K3, -1);   /* (C: round to B) */
    turn(EN_K2, 1); turn(EN_K2, 1);                     /* (T4 the last) */
    ok &= cbox_key == 11u && cbox_trk == NTRK - 1u;
    bad += check("SCL > BOX: K1 BOX, K2 TRK T1..T4, K3 KEY round C..B, K4 MAJ / MIN", ok);
    settings_export(&p);
    cbox_on = 0; cbox_trk = 0; cbox_key = 0; cbox_min = 0;
    ok = settings_import(&p, sizeof p) && cbox_on && cbox_trk == 3u && cbox_key == 11u && cbox_min;
    p.favorites.factory[ENGI_DIGITAL][30] = 0;    /* settings from before the box: OFF, T2, C MAJ */
    ok &= settings_import(&p, sizeof p) && !cbox_on && cbox_trk == 1u && !cbox_key && !cbox_min;
    bad += check("settings: the box's four values round trip; older settings read OFF T2 C MAJ", ok);

    reset();
    cbox_on = 1;
    go_page(GR_CBOX);
    key_down(K_DEG[1]);
    frame();
    if (dir) screen_save(dir, "cbox-page");
    key_up(K_DEG[1]);
    {   /* HOME (the LARGE strip, ORBIT): the chord left, a Seaboard finger right, the box's chord off the field */
        uint32_t x, y, left = 0;
        voice_t *v;
        ui.home = 1;
        ui_home_view = HV_ORBIT;
        key_down(K_DEG[4]);                       /* G on T2 */
        v = &trk[0].v[0];                         /* a Seaboard finger on T1 */
        v->active = v->gate = 1; v->note = 64; v->mch = 2; v->vel = 100;
        frames(64);
        orb_x0 = 124; orb_fw = 112;
        orb_update(62, 18);
        ok = orb[0].r[orb[0].head] && orb[0].x[orb[0].head] >= 124u;   /* the finger: in the right half */
        for (x = 0; x < NVOICE; x++)
            ok &= !orb[NVOICE + x].r[orb[NVOICE + x].head];               /* T2's chord: not on the field */
        orb_x0 = 4; orb_fw = 232;
        cv_begin(240, 62, T_BG);
        cv_rrect(3, 0, 234, 62, 5, T_SURF, T_BG);
        cv_bg = T_SURF;
        cv_oy = 0;
        graph_cbox_left(62);
        for (y = 0; y < 62u; y++)
            for (x = 4; x < 119u; x++)
                left += swap16(cv_px[y * cv_w + x]) == T_TEXT;
        ok &= left > 40u;
        bad += check("HOME, BOX ON: the chord's name in the left half, the Seaboard's finger in the right, the box's chord off it", ok);
        if (dir) screen_save(dir, "cbox-home");
        if (dir) {                                /* (Arbi's look: BANNER, LARGE) */
            ui_style = ST_BANNER;
            style_apply();
            ui_prefs |= PREF_LARGE;
            frames(64);
            screen_save(dir, "cbox-home-large");
            go_page(GR_CBOX);
            frames(64);
            screen_save(dir, "cbox-page-large");
            ui.home = 1;
            ui_prefs &= ~PREF_LARGE;
        }
        ui_home_view = 0;
        if (dir) screen_save(dir, "cbox-home-scope");
        v->active = v->gate = 0;
        key_up(K_DEG[4]);
    }
    return bad;
}

int main(int argc, char **argv)
{
    int bad = 0;
    bad += theory();
    bad += keys();
    bad += page(argc > 1 ? argv[1] : 0);
    printf(bad ? "chord box tests FAILED\n" : "chord box tests passed\n");
    return bad != 0;
}
