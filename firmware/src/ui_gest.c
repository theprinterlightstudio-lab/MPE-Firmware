/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork: GLO > STRIKE, GLIDE, SLIDE, PRESS, LIFT (the pages after SONG, in MPE mode): each gesture's curve (core.h
 * gest_curve), drawn big in the panel, input left to right, output bottom to top (GLIDE and SLIDE from the centre).
 *   KNOB 1 START   where the curve leaves the bottom (a dead zone; GLIDE / SLIDE: a zone round the centre), 0..94 %
 *   KNOB 2 MIDDLE  the output at half the travel after START: 50 % straight, more a soft curve, less a hard one
 *   KNOB 3 END     the output at full travel (how much the gesture does)
 *   KNOB 4 SHAPE   GLOBAL (the sound plays the GLOBAL curve; KNOB 1..3 then edit GLOBAL, for every sound), or a shape
 *                  of its own: LINEAR SOFT HARD ZONE STEEP GENTLE (SLIDE: V too), which KNOB 1..3 fine-tune (CUSTOM)
 * The sound's curves are mpe_gest[track] (stored with SAVE's user presets and the project: upreset.c, project.c); GLOBAL's
 * mpe_gest_glob, saved with the settings a moment after the last change (gest_poll). Included by ui_graph.c; the cards:
 * ui_draw.c, the knobs: ui_input.c edit_param */
static const char *const GEST_NAME[GEST_N] = {"STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT"};
enum { GS_LINEAR, GS_SOFT, GS_HARD, GS_ZONE, GS_STEEP, GS_GENTLE, GS_V, GS_N };
static const char *const GS_NAME[GS_N] = {"LINEAR", "SOFT", "HARD", "ZONE", "STEEP", "GENTLE", "V"};
static const uint8_t GS_VAL[GS_N][3] = {   /* START MIDDLE END, 2 % steps */
    {0, 25, 50}, {0, 35, 50}, {0, 15, 50}, {10, 25, 50}, {15, 10, 50}, {0, 18, 35}, {0, 25, 50}};
static uint8_t gest_dirty;                           /* GLOBAL changed, not saved yet */
static uint32_t gest_dirty_ms;
static void settings_save(void);

static int gest_page(uint32_t g) { return g == GR_GEST; }
static uint32_t gest_cur(void)                       /* the page's gesture */
{
    uint32_t g;
    for (g = 0; g < GEST_N; g++)
        if (str_eq(cur_page()->title, GEST_NAME[g]))
            return g;
    return 0;
}
static uint32_t gest_shapes(uint32_t g) { return g == GEST_SLIDE ? GS_N : GS_V; }
/* the bytes the page shows and KNOB 1..3 edit: the sound's own curve, else GLOBAL's */
static uint8_t *gest_edit_buf(uint32_t g) { return gest_own(song.sel % NTRK, g) ? mpe_gest[song.sel % NTRK] : mpe_gest_glob; }
/* the shape the sound's own curve is (GS_*), GS_N: none of them (CUSTOM) */
static uint32_t gest_shape_of(uint32_t g)
{
    const uint8_t *b = mpe_gest[song.sel % NTRK];
    uint32_t s, k, v = (b[GEST_FLAGS] & GEST_V) != 0u;
    for (s = 0; s < gest_shapes(g); s++) {
        for (k = 0; k < 3u && gest_get(b, g, k) == GS_VAL[s][k]; k++)
            ;
        if (k == 3u && (g != GEST_SLIDE || v == (s == GS_V)))
            return s;
    }
    return GS_N;
}

/* card slot of a gesture page: label, value, unit; 1 = bright (KNOB 4 on GLOBAL: KNOB 1..3 edit GLOBAL, as bright) */
static int gest_card(uint32_t slot, const char **label, char *val, const char **unit, int32_t *ratio)
{
    static const char *const LB[4] = {"START", "MIDDLE", "END", "SHAPE"};
    uint32_t g = gest_cur();
    *label = LB[slot & 3u];
    *unit = "";
    *ratio = -1;
    if (slot == 3u) {
        uint32_t s = gest_shape_of(g);
        str_cpy(val, !gest_own(song.sel % NTRK, g) ? "GLOBAL" : s < GS_N ? GS_NAME[s] : "CUSTOM", 12);
        return 1;
    }
    {
        int32_t v = gest_get(gest_edit_buf(g), g, slot);
        fmt_int(val, v * 2);
        *unit = "%";
        *ratio = v * 1000 / GEST_FULL;
    }
    return 1;
}

/* KNOB slot turned by steps on a gesture page */
static void gest_knob(uint32_t slot, int32_t steps)
{
    uint32_t g = gest_cur(), tr = song.sel % NTRK;
    if (!steps)
        return;
    if (slot == 3u) {                                /* SHAPE: GLOBAL, then the shapes */
        uint32_t s = gest_shape_of(g);
        int32_t cur = !gest_own(tr, g) ? 0 : s < GS_N ? (int32_t)s + 1 : 1;
        int32_t n = clamp(cur + (steps > 0 ? 1 : -1), 0, (int32_t)gest_shapes(g));
        uint32_t k;
        if (n == cur && s < GS_N)
            return;
        if (!n) {
            mpe_gest[tr][GEST_FLAGS] &= (uint8_t)~(1u << g);
            return;
        }
        for (k = 0; k < 3u; k++)
            gest_put(mpe_gest[tr], g, k, GS_VAL[n - 1][k]);
        if (g == GEST_SLIDE)
            mpe_gest[tr][GEST_FLAGS] = (uint8_t)(n - 1 == GS_V ? mpe_gest[tr][GEST_FLAGS] | GEST_V
                                                               : mpe_gest[tr][GEST_FLAGS] & ~GEST_V);
        mpe_gest[tr][GEST_FLAGS] |= (uint8_t)(1u << g);
        return;
    }
    {
        uint8_t *b = gest_edit_buf(g);
        gest_put(b, g, slot, gest_get(b, g, slot) + accel(EN_K1 + slot, steps, GEST_FULL));
        if (b == mpe_gest_glob) {
            gest_dirty = 1;
            gest_dirty_ms = fm1_ms;
        }
    }
}

/* SAVE tapped on a gesture page, ARP, ARP 2, SCL or CHORD: the sound's curves and its ARP / SCL / CHORD kept for it
 * in place (core.h gest_tab), whichever sound it is, replacing what it had. The preset itself is not written */
static int gest_save_page(void)
{
    const page_t *pg = cur_page();
    return !ui.home && (pg->graph == GR_GEST || pg->fam == FAM_ARP || pg->fam == FAM_SCL);
}
static void gest_save(void)
{
    track_t *t = TSEL;
    uint32_t tr = song.sel % NTRK, i;
    int32_t k = gest_tab_find(t->eng_req, t->preset, t->user);
    uint8_t *e;
    for (i = 0; k < 0 && i < GEST_TAB_N; i++)
        if (gest_tab[i * GEST_TAB_E] != 1u)
            k = (int32_t)i;
    if (k < 0) {
        ui_message("SOUND MEMORY FULL");
        return;
    }
    e = &gest_tab[(uint32_t)k * GEST_TAB_E];
    memset(e, 0, GEST_TAB_E);
    e[0] = 1u;
    e[1] = t->eng_req;
    e[2] = t->user ? 0u : t->preset;
    e[3] = t->user;
    memcpy(e + 4, mpe_gest[tr], GEST_BYTES);
    e[GEST_TAB_KEPT] = 1u;
    for (i = 0; i < sizeof SND_KEEP; i++)
        e[GEST_TAB_KEPT + 1u + i] = (uint8_t)(clamp(motion_base_value(t, SND_KEEP[i]), -64, 127) + 64);
    ui_message("SAVED WITH THE SOUND");
    gest_dirty = 0;
    settings_save();
}

/* GLOBAL edited: saved with the settings once it rests 2 s, or the page is left */
static void gest_poll(void)
{
    if (gest_dirty && (!gest_page(cur_page()->graph) || ui.home || (uint32_t)(fm1_ms - gest_dirty_ms) > 2000u)) {
        gest_dirty = 0;
        settings_save();
    }
}

/* the curve between top and bot (canvas rows), thick px (THEME), its axes (RAISE), START MIDDLE END as dots of d px (the
 * knob turned: the accent) */
static void gest_curve_draw(uint16_t c, int32_t top, int32_t bot, int32_t thick, int32_t d)
{
    uint32_t g = gest_cur(), tr = song.sel % NTRK, bi = g == GEST_GLIDE || g == GEST_SLIDE, i;
    const uint8_t *b = gest_src(tr, g);
    int32_t x0 = 20, x1 = 220, px = 0, py = 0;
    int32_t v = bi && (b[GEST_FLAGS] & GEST_V) && g == GEST_SLIDE, mid = bi && !v ? (top + bot) / 2 : bot;
    int32_t s = gest_get(b, g, GK_START), m = gest_get(b, g, GK_MID), e = gest_get(b, g, GK_END);
    cv_rect(x0, mid, x1 - x0 + 1, 1, T_RAISE);
    cv_rect(bi ? (x0 + x1) / 2 : x0, top, 1, bot - top + 1, T_RAISE);
    for (i = 0; i <= 100u; i++) {
        int32_t in = bi ? ((int32_t)i - 50) * 32767 / 50 : (int32_t)i * 32767 / 100, out, x, y;
        out = bi ? gest_curve_bi(tr, g, in) : gest_curve(tr, g, in);
        x = x0 + (int32_t)i * (x1 - x0) / 100;
        y = bi && !v ? mid - out * (mid - top) / 32767 : bot - out * (bot - top) / 32767;
        if (i)
            cv_line_t(px, py, x, y, c, thick);
        px = x;
        py = y;
    }
    {
        int32_t xs = bi ? (x0 + x1) / 2 + s * (x1 - x0) / 2 / GEST_FULL : x0 + s * (x1 - x0) / GEST_FULL;
        int32_t xe = x1, xm = (xs + xe) / 2, hot = ui.hot_t ? (int32_t)ui.hot_col : -1;
        int32_t yb = bi && !v ? mid : bot, h = yb - top, r = d / 2;
        cv_rrect(xs - r, yb - r, d, d, r, hot == 0 ? T_ACCENT : c, T_SURF);
        cv_rrect(xm - r, yb - m * h / GEST_FULL - r, d, d, r, hot == 1 ? T_ACCENT : c, T_SURF);
        cv_rrect(xe - r, yb - e * h / GEST_FULL - r, d, d, r, hot == 2 ? T_ACCENT : c, T_SURF);
    }
}

/* a curve page, whole (ui_draw.c ui_draw_page): no cards, the curve over their place and the panel's (Y_LABEL ..
 * Y_FOOT), whose curve it is (and its shape) small at the top; drawn as two canvases, again only when it changes */
static void gest_paint(int32_t oy, int32_t H)
{
    uint32_t g = gest_cur(), tr = song.sel % NTRK, s = gest_shape_of(g);
    char b[32];
    cv_oy = oy;
    cv_rrect(3, 0, 234, H, 6, T_SURF, T_BG);
    if (!gest_own(tr, g))
        str_cpy(b, "GLOBAL: ALL SOUNDS", sizeof b);
    else {
        str_cpy(b, "THIS SOUND: ", sizeof b);
        str_cpy(b + str_len(b), s < GS_N ? GS_NAME[s] : "CUSTOM", sizeof b - str_len(b));
    }
    cv_text_on(12, 6, &AF_S, b, T_MID, T_SURF);
    gest_curve_draw(T_THEME, 26, H - 14, 4, 11);
    cv_oy = 0;
}
static void gest_full(void)
{
    static uint32_t sig;
    int32_t H = foot_y() - Y_LABEL - 2, h1 = H / 2;
    uint32_t h = fnv(fnv(2166136261u + gest_cur() * 131u + song.sel * 7u, mpe_gest[song.sel % NTRK], GEST_BYTES),
                     mpe_gest_glob, GEST_BYTES) ^ (ui.hot_t ? ui.hot_col + 1u : 0u) * 2654435761u;
    if (!ui.force && h == sig)
        return;
    sig = h;
    cv_begin(240, (uint32_t)h1, T_BG);
    gest_paint(0, H);
    cv_blit(0, Y_LABEL);
    cv_begin(240, (uint32_t)(H - h1), T_BG);
    gest_paint(-h1, H);
    cv_blit(0, Y_LABEL + (uint32_t)h1);
}

/* the panel (MENU > LARGE's strip and the page's own graph; a curve page draws gest_full instead) */
static void graph_gest(uint16_t c)
{
    uint32_t g = gest_cur(), tr = song.sel % NTRK, bi = g == GEST_GLIDE || g == GEST_SLIDE, i;
    const uint8_t *b = gest_src(tr, g);
    int32_t x0 = 20, x1 = 222, top = graph_ht >= 100 ? 10 : 4, bot = 92 * graph_ht / 100, px = 0, py = 0;
    int32_t v = bi && (b[GEST_FLAGS] & GEST_V) && g == GEST_SLIDE, mid = bi && !v ? (top + bot) / 2 : bot;
    int32_t s = gest_get(b, g, GK_START), m = gest_get(b, g, GK_MID), e = gest_get(b, g, GK_END);
    if (graph_ht >= 100)                             /* (MENU > LARGE's strip: the curve alone; KNOB 4 says whose) */
        cv_text(PANEL_X0, 4 - GOY, &AF_S, gest_own(tr, g) ? "THIS SOUND" : "GLOBAL: ALL SOUNDS", T_MID);
    cv_rect(x0, mid, x1 - x0 + 1, 1, T_RAISE);       /* the zero line */
    cv_rect(bi ? (x0 + x1) / 2 : x0, top, 1, bot - top + 1, T_RAISE);   /* the input's rest */
    for (i = 0; i <= 100u; i++) {
        int32_t in = bi ? ((int32_t)i - 50) * 32767 / 50 : (int32_t)i * 32767 / 100, out, x, y;
        out = bi ? gest_curve_bi(tr, g, in) : gest_curve(tr, g, in);
        x = x0 + (int32_t)i * (x1 - x0) / 100;
        y = bi && !v ? mid - out * (mid - top) / 32767 : bot - out * (bot - top) / 32767;
        if (i)
            cv_line_t(px, py, x, y, c, 3);
        px = x;
        py = y;
    }
    {   /* the three points (right of the centre for GLIDE / SLIDE) */
        int32_t xs = bi ? (x0 + x1) / 2 + s * (x1 - x0) / 2 / GEST_FULL : x0 + s * (x1 - x0) / GEST_FULL;
        int32_t xe = x1, xm = (xs + xe) / 2, hot = ui.hot_t ? (int32_t)ui.hot_col : -1;
        int32_t yb = bi && !v ? mid : bot, h = yb - top;
        cv_rrect(xs - 3, yb - 3, 7, 7, 3, hot == 0 ? T_ACCENT : c, T_SURF);
        cv_rrect(xm - 3, yb - m * h / GEST_FULL - 3, 7, 7, 3, hot == 1 ? T_ACCENT : c, T_SURF);
        cv_rrect(xe - 6, yb - e * h / GEST_FULL - 3, 7, 7, 3, hot == 2 ? T_ACCENT : c, T_SURF);
    }
}
