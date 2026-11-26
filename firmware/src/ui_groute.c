/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork, EDIT > GESTURES (MPE mode): where each of the five gestures goes, per sound, and what Slide and Press come
 * in on (the controller's: MIDI settings). The cards: KNOB 1 the gesture, KNOB 2 its destination (DEFAULT: the
 * Seaboard-style expression of voice.c mpe_expr; OFF; or one of the matrix's destinations, mod.c MD_*), KNOB 3 its amount
 * (DEFAULT: 0..200 % of the default; a destination: the matrix's AMT, -64..64), KNOB 4 its source (SLIDE: the CC, PRESS:
 * channel pressure, poly aftertouch or a CC; STRIKE GLIDE LIFT are the note's own). The panel lists all five. SAVE
 * tapped here keeps them with the sound in place (ui_gest.c gest_save), as the curves. Included by ui_graph.c after
 * ui_gest.c */
static uint8_t gr_sel;                               /* the gesture KNOB 1 picked (GEST_*) */
static int gr_page(void) { return !ui.home && cur_page()->graph == GR_GROUTE; }
static const char *const GR_DEFNAME[GEST_N] = {"ATK+CUT", "PITCH", "CUTOFF", "LEVEL+CUT", "REL CUT"};
/* gesture g's destination as shown: what DEFAULT does, OFF, or the matrix destination's name */
static const char *gr_dst_name(uint32_t g)
{
    uint32_t r = mpe_rt[song.sel % NTRK][g % GEST_N];
    return r == GRT_DEF ? GR_DEFNAME[g % GEST_N] : r == GRT_OFF ? "OFF" : N_MDST[(r - GRT_DST) % NELEM(N_MDST)];
}
static void gr_amt_text(char *b, uint32_t g)
{
    uint32_t tr = song.sel % NTRK, r = mpe_rt[tr][g % GEST_N];
    int32_t a = mpe_ra[tr][g % GEST_N];
    if (r == GRT_OFF)
        str_cpy(b, "--", 8);
    else if (r == GRT_DEF) {
        fmt_int(b, 100 + a);
        str_cpy(b + str_len(b), "%", 2);
    } else {
        b[0] = a > 0 ? '+' : 0;
        fmt_int(b + (a > 0), a);
    }
}
static void gr_src_text(char *b, uint32_t g)
{
    if (g == GEST_SLIDE) {
        str_cpy(b, "CC", 8);
        fmt_int(b + 2, (int32_t)mpe_slide_cc());
    } else if (g == GEST_PRESS) {
        if (mpe_src_press < 2u)
            str_cpy(b, mpe_src_press ? "POLY AT" : "CH AT", 10);
        else {
            str_cpy(b, "CC", 8);
            fmt_int(b + 2, (int32_t)mpe_src_press - 2);
        }
    } else
        str_cpy(b, g == GEST_STRIKE ? "VEL" : g == GEST_GLIDE ? "BEND" : "REL VEL", 10);
}
/* the cards: GESTURE, TO, AMOUNT, SOURCE */
static void gr_card(uint32_t c, const char **lb, char *val, const char **u, int32_t *r)
{
    static const char *const LB[4] = {"GEST", "TO", "DEPTH", "SOURCE"};
    static const char *const NM[GEST_N] = {"STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT"};
    uint32_t g = gr_sel % GEST_N, tr = song.sel % NTRK;
    *lb = LB[c & 3u];
    *u = "";
    *r = 0;
    if (c == 0u) {
        str_cpy(val, NM[g], 10);
        *r = (int32_t)g * 250;
    } else if (c == 1u) {
        str_cpy(val, gr_dst_name(g), 12);
        *r = (int32_t)mpe_rt[tr][g] * 45;
    } else if (c == 2u) {
        gr_amt_text(val, g);
        *r = mpe_rt[tr][g] == GRT_DEF ? (100 + mpe_ra[tr][g]) * 5 : (mpe_ra[tr][g] + 64) * 8;
    } else
        gr_src_text(val, g);
}
static void gr_knob(uint32_t slot, int32_t steps)
{
    uint32_t tr = song.sel % NTRK, g = gr_sel % GEST_N;
    if (!steps)
        return;
    if (slot == 0u) {
        gr_sel = (uint8_t)clamp((int32_t)gr_sel + steps, 0, GEST_N - 1);
    } else if (slot == 1u) {
        int32_t r = clamp((int32_t)mpe_rt[tr][g] + steps, GRT_DEF, GRT_MAX);
        if ((uint32_t)r == mpe_rt[tr][g])
            return;
        mpe_ra[tr][g] = (int8_t)(r >= GRT_DST ? (mpe_rt[tr][g] >= GRT_DST ? mpe_ra[tr][g] : 32) : 0);   /* (into the
                                                      * destinations: +32; DEFAULT: 100 %) */
        mpe_rt[tr][g] = (uint8_t)r;
    } else if (slot == 2u) {
        if (mpe_rt[tr][g] == GRT_OFF)
            return;
        mpe_ra[tr][g] = (int8_t)(mpe_rt[tr][g] == GRT_DEF ? clamp(mpe_ra[tr][g] + steps * 5, -100, 100)
                                                         : clamp(mpe_ra[tr][g] + steps, -64, 64));
    } else if (g == GEST_SLIDE) {                    /* SOURCE: the controller's (MIDI settings) */
        int32_t cc = clamp((int32_t)mpe_slide_cc() + steps, 0, 119);
        mpe_src_slide = (uint8_t)(cc + 1);
        settings_later();
    } else if (g == GEST_PRESS) {
        mpe_src_press = (uint8_t)clamp((int32_t)mpe_src_press + steps, 0, 121);
        settings_later();
    }
}
/* the panel: the five, where each goes and how much; the one picked in the accent */
static void graph_groute(void)
{
    static const char *const NM[GEST_N] = {"STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT"};
    int32_t h = (int32_t)graph_h(), rh = (h - 4) / (int32_t)GEST_N, y;
    uint32_t g;
    char b[24];
    for (g = 0; g < GEST_N; g++) {
        uint16_t col = g == gr_sel ? T_ACCENT : T_TEXT;
        y = 2 + (int32_t)g * rh + (rh - AF_S.h) / 2;
        cv_text(8, y, &AF_S, NM[g], col);
        str_cpy(b, gr_dst_name(g), sizeof b);
        cv_text(84, y, &AF_S, b, g == gr_sel ? T_ACCENT : T_MID);
        gr_amt_text(b, g);
        cv_text_r(232, y, &AF_S, b, col, T_SURF);
    }
}
static uint32_t gr_sig(void)
{
    uint32_t h = fnv(2166136261u + gr_sel * 131u + song.sel * 7u, mpe_rt[song.sel % NTRK], GEST_N);
    h = fnv(h, (const uint8_t *)mpe_ra[song.sel % NTRK], GEST_N);
    return h + mpe_src_slide * 977u + mpe_src_press * 7919u;
}
