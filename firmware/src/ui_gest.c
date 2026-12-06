/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork: GLO > STRIKE, GLIDE, SLIDE, PRESS, LIFT (the pages after SONG, in MPE mode): each gesture's curve (core.h
 * gest_curve) over the whole page, input left to right, output bottom to top (GLIDE and SLIDE from the centre), four
 * points:
 *   KNOB 1 START  where the curve leaves the bottom (a dead zone; GLIDE / SLIDE: a zone round the centre), 0..94 %; turned
 *                 on left past the corner it goes up the left edge: no dead zone, the curve starts that high
 *   KNOB 2 P1     the output a third of the way after START
 *   KNOB 3 P2     the output two thirds of the way
 *   KNOB 4 END    the output at full travel (how much the gesture does)
 *   SELECT SHAPE  GLOBAL (the sound plays the GLOBAL curve; KNOB 1..4 then edit GLOBAL, for every sound), or a shape of
 *                 its own: LINEAR SOFT HARD S-CURVE ZONE STEEP GENTLE (SLIDE: V too), which KNOB 1..4 fine-tune (CUSTOM)
 * OCT+ (ARBI): the DEPTH row, what the gesture does after its curve (core.h GD_*), KNOB 1..4 one each (GLIDE: BEND RNG,
 * MENU > MIDI's); OCT- the curve again. The curve page also shows where the newest finger is on the curve (a dot).
 * The sound's curves are mpe_gest[track] (stored with SAVE's user presets and the project: upreset.c, project.c); GLOBAL's
 * mpe_gest_glob, saved with the settings a moment after the last change (gest_poll). Included by ui_graph.c; drawn by
 * ui_draw.c (gest_full), the knobs: ui_input.c edit_param, SELECT: ui_input.c */
static const char *const GEST_NAME[GEST_N] = {"STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT"};
enum { GS_LINEAR, GS_SOFT, GS_HARD, GS_S, GS_ZONE, GS_STEEP, GS_GENTLE, GS_V, GS_N };
static const char *const GS_NAME[GS_N] = {"LINEAR", "SOFT", "HARD", "S-CURVE", "ZONE", "STEEP", "GENTLE", "V"};
static const uint8_t GS_VAL[GS_N][GK_N] = {   /* START P1 P2 END, 2 % steps */
    {0, 17, 33, 50}, {0, 27, 42, 50}, {0, 7, 20, 50}, {0, 8, 42, 50}, {10, 17, 33, 50}, {15, 4, 14, 50},
    {0, 12, 23, 35}, {0, 17, 33, 50}};
static uint8_t gest_dirty;                           /* GLOBAL changed, not saved yet */
static uint8_t gest_all;                             /* SELECT on ALL SOUNDS: KNOB 1..4 edit GLOBAL (not kept) */
static uint32_t gest_dirty_ms;
#define HAVE_GEST_ROW 1                              /* (editor_panel.c) */
static uint8_t gest_row;                             /* ARBI: 0 the curve, 1 the DEPTH row (OCT+ / OCT-) */
static void settings_save(void);
static void settings_later(void);
/* ARBI: the DEPTH row's knobs, gesture by gesture: a core.h GD_* field, GD_BEND (GLIDE: MENU > MIDI > BEND RNG), or none */
#define GD_NONE 0xFFu
#define GD_BEND 0xFEu
static const uint8_t GD_ROW[GEST_N][4] = {
    {GD_STRIKE_LVL, GD_STRIKE_BRT, GD_STRIKE_ATK, GD_NONE},   /* STRIKE */
    {GD_BEND, GD_NONE, GD_NONE, GD_NONE},                      /* GLIDE */
    {GD_SLIDE_BRT, GD_NONE, GD_NONE, GD_NONE},                 /* SLIDE */
    {GD_PRESS_LVL, GD_PRESS_BRT, GD_NONE, GD_NONE},            /* PRESS */
    {GD_LIFT_BRT, GD_LIFT_REL, GD_NONE, GD_NONE}};             /* LIFT */
static const char *const GD_LABEL[GD_N] = {"LEVEL", "BRIGHT", "LEVEL", "BRIGHT", "ATTACK", "BRIGHT", "BRIGHT", "RELEASE"};
static void midi_bend_menu(uint32_t v)               /* (GLIDE's DEPTH: BEND RNG, as MENU > MIDI sets it) */
{
    mpe_bend_set(v);
    settings_later();
}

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
/* ARBI: gesture g's DEPTH fields of src into dst (a sound taking GLOBAL's curve takes its DEPTH too) */
static void gd_take(uint8_t *dst, const uint8_t *src, uint32_t g)
{
    uint32_t f;
    for (f = 0; f < GD_N; f++)
        if (GD_GEST[f] == g)
            gd_put(dst, f, gd_get(src, f));
}
/* the bytes the page shows and KNOB 1..4 edit: the sound's own curve, else GLOBAL's */
static uint8_t *gest_edit_buf(uint32_t g)
{
    uint32_t tr = song.sel % NTRK, k;
    if (gest_all)
        return mpe_gest_glob;
    if (!gest_own(tr, g)) {                          /* the sound's own from the first turn: GLOBAL's curve copied */
        for (k = 0; k < GK_N; k++)
            gest_put(mpe_gest[tr], g, k, gest_get(mpe_gest_glob, g, k));
        if (g == GEST_SLIDE)
            mpe_gest[tr][GEST_FLAGS] = (uint8_t)((mpe_gest[tr][GEST_FLAGS] & ~GEST_V) | (mpe_gest_glob[GEST_FLAGS] & GEST_V));
        gd_take(mpe_gest[tr], mpe_gest_glob, g);
        mpe_gest[tr][GEST_FLAGS] |= (uint8_t)(1u << g);
    }
    return mpe_gest[tr];
}
static const uint8_t *gest_show_buf(uint32_t g) { return gest_all || !gest_own(song.sel % NTRK, g) ? mpe_gest_glob : mpe_gest[song.sel % NTRK]; }
/* the shape the sound's own curve is (GS_*), GS_N: none of them (CUSTOM) */
static uint32_t gest_shape_of(uint32_t g)
{
    const uint8_t *b = mpe_gest[song.sel % NTRK];
    uint32_t s, k, v = (b[GEST_FLAGS] & GEST_V) != 0u;
    for (s = 0; s < gest_shapes(g); s++) {
        for (k = 0; k < GK_N && gest_get(b, g, k) == GS_VAL[s][k]; k++)
            ;
        if (k == GK_N && (g != GEST_SLIDE || v == (s == GS_V)))
            return s;
    }
    return GS_N;
}

/* card slot of a gesture page (what XL and the lints read; the page itself draws the curve): label, value */
/* ARBI: DEPTH knob slot of gesture g: its label, its value as text (STD: as before), its unit; 0: no knob there */
static int gd_card(uint32_t g, uint32_t slot, const char **label, char *val, const char **unit, int32_t *ratio)
{
    uint32_t f = GD_ROW[g % GEST_N][slot & 3u], v;
    *unit = "";
    *ratio = 0;
    val[0] = 0;
    if (f == GD_NONE) {
        *label = "";
        return 0;
    }
    if (f == GD_BEND) {
        *label = "BEND";
        fmt_int(val, mpe_bend);
        *unit = "ST";
        *ratio = (int32_t)mpe_bend * 1000 / (int32_t)MPE_BEND_MAX;
        return 1;
    }
    *label = GD_LABEL[f];
    v = gd_get(gest_show_buf(g), f);
    *ratio = (int32_t)v * 1000 / (int32_t)GD_MAX;
    if (!v) {
        str_cpy(val, "STD", 8);
        return 1;
    }
    if (f == GD_PRESS_LVL || f == GD_STRIKE_LVL) {
        fmt_int(val, 6 * (int32_t)v);
        *unit = "DB";
    } else if (f == GD_STRIKE_ATK || f == GD_LIFT_REL) {
        if (v == 1u)
            str_cpy(val, "OFF", 8);
        else
            fmt_int(val, (int32_t)v - 1);
    } else
        fmt_int(val, (f == GD_LIFT_BRT ? -10 : 10) * ((int32_t)v - 1));
    return 1;
}

static int gest_card(uint32_t slot, const char **label, char *val, const char **unit, int32_t *ratio)
{
    static const char *const LB[4] = {"START", "P1", "P2", "END"};
    uint32_t g = gest_cur();
    int32_t v;
    if (gest_row) {
        gd_card(g, slot, label, val, unit, ratio);
        return 1;
    }
    v = gest_get(gest_show_buf(g), g, slot & 3u);
    *label = LB[slot & 3u];
    *unit = "";
    fmt_int(val, v * 2);
    *ratio = v * 1000 / GEST_FULL;
    return 1;
}

/* KNOB slot (0..3) turned by steps on a gesture page; slot 4: SELECT, the shape */
static void gest_knob(uint32_t slot, int32_t steps)
{
    uint32_t g = gest_cur(), tr = song.sel % NTRK;
    if (!steps)
        return;
    if (gest_row && slot < 4u) {                     /* ARBI: the DEPTH row, a value a detent */
        uint32_t f = GD_ROW[g][slot];
        uint8_t *b;
        if (f == GD_NONE)
            return;
        if (f == GD_BEND) {
            midi_bend_menu((uint32_t)clamp((int32_t)mpe_bend + steps, 0, (int32_t)MPE_BEND_MAX));
            return;
        }
        b = gest_edit_buf(g);
        gd_put(b, f, (uint32_t)clamp((int32_t)gd_get(b, f) + clamp(steps, -(int32_t)GD_MAX, (int32_t)GD_MAX), 0,
                                     (int32_t)GD_MAX));
        if (b == mpe_gest_glob) {
            gest_dirty = 1;
            gest_dirty_ms = fm1_ms;
        }
        return;
    }
    if (slot == 4u) {                                /* SELECT: ALL SOUNDS (GLOBAL edited), GLOBAL, the shapes */
        uint32_t s = gest_shape_of(g);
        int32_t cur = gest_all ? -1 : !gest_own(tr, g) ? 0 : s < GS_N ? (int32_t)s + 1 : 1;
        int32_t n = clamp(cur + (steps > 0 ? 1 : -1), -1, (int32_t)gest_shapes(g));
        uint32_t k;
        if (n == cur && s < GS_N)
            return;
        gest_all = (uint8_t)(n < 0);
        if (n <= 0) {
            mpe_gest[tr][GEST_FLAGS] &= (uint8_t)~(1u << g);
            return;
        }
        if (!gest_own(tr, g))                        /* (ARBI: from GLOBAL: its DEPTH comes along) */
            gd_take(mpe_gest[tr], mpe_gest_glob, g);
        for (k = 0; k < GK_N; k++)
            gest_put(mpe_gest[tr], g, k, GS_VAL[n - 1][k]);
        if (g == GEST_SLIDE)
            mpe_gest[tr][GEST_FLAGS] = (uint8_t)(n - 1 == GS_V ? mpe_gest[tr][GEST_FLAGS] | GEST_V
                                                               : mpe_gest[tr][GEST_FLAGS] & ~GEST_V);
        mpe_gest[tr][GEST_FLAGS] |= (uint8_t)(1u << g);
        return;
    }
    {
        uint8_t *b = gest_edit_buf(g);
        uint32_t k = slot & 3u;
        gest_put(b, g, k, gest_get(b, g, k) + accel(EN_K1 + k, steps, gest_max(k) - gest_min(k)));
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
    return !ui.home && (pg->graph == GR_GEST || pg->graph == GR_GROUTE || pg->fam == FAM_ARP || pg->fam == FAM_SCL);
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
    for (i = 0; i < GEST_N; i++) {                       /* (EDIT > GESTURES: where each goes, beside the entry) */
        gest_rt[((uint32_t)k * GEST_N + i) * 2u] = mpe_rt[tr][i];
        gest_rt[((uint32_t)k * GEST_N + i) * 2u + 1u] = (uint8_t)(mpe_ra[tr][i] + 128);
    }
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
    if (gest_all && (ui.home || !gest_page(cur_page()->graph)))
        gest_all = 0;                                /* (ALL SOUNDS: only while on the page) */
    if (gest_row && (ui.home || !gest_page(cur_page()->graph)))
        gest_row = 0;                                /* (ARBI: a curve page opens on its curve) */
    if (gest_dirty && (!gest_page(cur_page()->graph) || ui.home || (uint32_t)(fm1_ms - gest_dirty_ms) > 2000u)) {
        gest_dirty = 0;
        settings_save();
    }
}

/* ARBI: where gesture g of the selected part is now (the newest Seaboard finger; STRIKE the last note-on), as the
 * curve takes it (GLIDE / SLIDE -32768..32767); 0: nothing to show */
static int gest_live(uint32_t g, int32_t *x)
{
    uint32_t tr = song.sel % NTRK, f = glane_fing[tr];
    const midi_channel_t *c;
    if (song.g[G_ROUTE] != ROUTE_MPE)
        return 0;
    if (g == GEST_STRIKE) {
        *x = (int32_t)gest_last_vel[tr] * 258;
        return gest_last_vel[tr] != 0u;
    }
    if (!f || f > 16u)
        return 0;
    c = &midi_ch[f - 1u];
    if (!c->owned[tr] && g != GEST_LIFT)
        return 0;
    *x = g == GEST_GLIDE ? (int32_t)c->bend * 4 : g == GEST_SLIDE ? ((int32_t)c->cc74 - 64) * 512 :
         g == GEST_PRESS ? (int32_t)c->at * 258 : (int32_t)c->lift * 258;
    return g != GEST_LIFT || c->lift;
}
static uint32_t gest_live_sig(uint32_t g)            /* (the dot moved: a 1 % step; none: 0) */
{
    int32_t x;
    return gest_live(g, &x) ? (uint32_t)((x + 32768) / 328) + 1u : 0u;
}

/* the curve between top and bot (canvas rows), thick px (THEME), its axes (RAISE), its four points as dots of d px
 * (the knob turned: the accent) */
static void gest_curve_draw(uint16_t c, int32_t top, int32_t bot, int32_t thick, int32_t d)
{
    uint32_t g = gest_cur(), tr = song.sel % NTRK, bi = g == GEST_GLIDE || g == GEST_SLIDE, i;
    const uint8_t *b = gest_show_buf(g);
    int32_t x0 = 20, x1 = 220, px = 0, py = 0;
    int32_t v = bi && (b[GEST_FLAGS] & GEST_V) && g == GEST_SLIDE, mid = bi && !v ? (top + bot) / 2 : bot;
    int32_t s = gest_get(b, g, GK_START);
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
    {   /* the four points (right of the centre for GLIDE / SLIDE) */
        int32_t sx = s > 0 ? s : 0, sy = s < 0 ? -s : 0;   /* (START below 0: up the left edge) */
        int32_t xs = bi ? (x0 + x1) / 2 + sx * (x1 - x0) / 2 / GEST_FULL : x0 + sx * (x1 - x0) / GEST_FULL;
        int32_t hot = ui.hot_t ? (int32_t)ui.hot_col : -1, yb = bi && !v ? mid : bot, h = yb - top, r = d / 2, k;
        for (k = 0; k < (int32_t)GK_N; k++) {
            int32_t xk = xs + (x1 - xs) * k / 3, yk = yb - (k ? gest_get(b, g, (uint32_t)k) : sy) * h / GEST_FULL;
            if (k == 3)
                xk -= r / 2;                         /* (inside the panel) */
            cv_rrect(xk - r, yk - r, d, d, r, hot == k ? T_ACCENT : c, T_SURF);
        }
    }
    {   /* ARBI: the finger, on the curve (a ring in the accent) */
        int32_t in, out, x, y, dd = d + d / 2, r = dd / 2;
        if (gest_live(g, &in)) {
            out = bi ? gest_curve_bi(tr, g, in) : gest_curve(tr, g, in);
            x = bi ? (x0 + x1) / 2 + (int32_t)((int64_t)in * ((x1 - x0) / 2) / 32768) : x0 + in * (x1 - x0) / 32767;
            y = bi && !v ? mid - out * (mid - top) / 32767 : bot - out * (bot - top) / 32767;
            cv_rrect(x - r, y - r, dd, dd, r, T_ACCENT, T_SURF);
            cv_rrect(x - r + 3, y - r + 3, dd - 6, dd - 6, r - 3, T_SURF, T_ACCENT);
        }
    }
}

/* ARBI: the DEPTH row over the curve's place: each knob's name and value, large, the knob turned in the accent */
static void gd_paint(uint32_t g, int32_t top, int32_t bot)
{
    uint32_t k, n = 0;
    int32_t rh, y, hot = ui.hot_t ? (int32_t)ui.hot_col : -1;
    for (k = 0; k < 4u; k++)
        n += GD_ROW[g][k] != GD_NONE;
    rh = n ? (bot - top) / (int32_t)(n > 2u ? n : 2u) : 0;
    if (rh > 44)
        rh = 44;
    for (k = 0, y = top; k < 4u; k++) {
        const char *lb, *u;
        char val[16], line[24];
        int32_t r;
        uint16_t col = hot == (int32_t)k ? T_ACCENT : T_TEXT;
        if (!gd_card(g, k, &lb, val, &u, &r))
            continue;
        str_cpy(line, val, sizeof line);
        if (u[0]) {
            str_cpy(line + str_len(line), " ", sizeof line - str_len(line));
            str_cpy(line + str_len(line), u, sizeof line - str_len(line));
        }
        cv_text(14, y + (rh - 15) / 2, &AF_M, lb, hot == (int32_t)k ? T_ACCENT : T_MID);
        cv_text_r(226, y + (rh - 28) / 2, large_face_has(line) ? &AF_L : &AF_M, line, col, T_SURF);
        cv_rect(14, y + rh - 1, 212, 1, T_RAISE);
        y += rh;
    }
}

/* a curve page, whole (ui_draw.c ui_draw_page): no cards, the curve over their place and the panel's (Y_LABEL ..
 * the footer), whose curve it is (and its shape) small at the top; drawn as two canvases, again only when it changes */
static void gest_paint(int32_t oy, int32_t H)
{
    uint32_t g = gest_cur(), tr = song.sel % NTRK, s = gest_shape_of(g);
    char b[32];
    cv_oy = oy;
    cv_rrect(3, 0, 234, H, 6, T_SURF, T_BG);
    GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H, "curve name centred");
    cv_text_in(0, 4, 240, large_face_has(GEST_NAME[g]) ? &AF_L : &AF_M, GEST_NAME[g], T_TEXT, T_SURF);   /* the gesture, big */
    if (gest_row)                                    /* (ARBI: the DEPTH row) */
        str_cpy(b, gest_all ? "DEPTH: ALL SOUNDS" : gest_own(tr, g) ? "DEPTH: THIS SOUND" : "DEPTH: GLOBAL", sizeof b);
    else if (gest_all)
        str_cpy(b, "EDITING: ALL SOUNDS", sizeof b);
    else if (!gest_own(tr, g))
        str_cpy(b, "THIS SOUND USES GLOBAL", sizeof b);
    else {
        str_cpy(b, "THIS SOUND: ", sizeof b);
        str_cpy(b + str_len(b), s < GS_N ? GS_NAME[s] : "CUSTOM", sizeof b - str_len(b));
    }
    GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H, "curve whose centred");
    cv_text_in(0, 34, 240, &AF_S, b, gest_all ? T_ACCENT : T_MID, T_SURF);
    if (gest_row)
        gd_paint(g, 52, H - 8);
    else
        gest_curve_draw(T_THEME, 52, H - 12, 4, 11);
    cv_oy = 0;
}
static void gest_full(void)
{
    static uint32_t sig;
    int32_t H = foot_y() - Y_LABEL - 2, h1 = H / 2;
    uint32_t h = fnv(fnv(2166136261u + gest_cur() * 131u + song.sel * 7u + gest_all * 977u, mpe_gest[song.sel % NTRK], GEST_BYTES),
                     mpe_gest_glob, GEST_BYTES) ^ (ui.hot_t ? ui.hot_col + 1u : 0u) * 2654435761u ^
                 (gest_row ? 0x9E3779B9u ^ (uint32_t)mpe_bend * 40503u : gest_live_sig(gest_cur()) * 2246822519u);   /* (ARBI) */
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
    gest_curve_draw(c, graph_ht >= 100 ? 10 : 4, 92 * graph_ht / 100, 3, 7);
}
