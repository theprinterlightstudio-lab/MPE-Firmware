/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the piano roll's pages (SEQ in MPE mode, roll.c). Included by ui_graph.c after ui_grid64.c.
 *   ROLL  the take over the whole page (the small footer): a thin tab with the knobs, the rows of the notes played, each
 *         note a bar coloured by its PRESS (dark red, the accent, amber), a white cap as hard as its STRIKE, its GLIDE a
 *         white line moving across the rows, its SLIDE blue ticks along its top, its tail pointed by its LIFT; the beats,
 *         the bars, the playhead, the fingers recording (REC red).
 *         KNOB 1 SCROLL (a beat a detent)  KNOB 2 ZOOM (1 .. 32 bars)  KNOB 3 NOTE (in time order)  KNOB 4 VIEW
 *         OCT+ QUANTISE the note (none picked: all), OCT- DELETE it, EDIT the NOTE page
 *   NOTE  the note picked: PITCH START LENGTH STRIKE, EDIT: its SHAPE (LIFT, PRESS SLIDE GLIDE scaled to a peak); the
 *         panel its three curves
 *   TAKE  LENGTH (steps, a bar a detent) QUANT MODE COUNT; the panel the whole take, the view; OCT+ SAVE, OCT- REVERT
 * SAVE on these pages saves the take (held: REVERT, the saved one back). Drawn by ui_draw.c (roll_full, ur_cols) and
 * ui_graph.c (ur_graph), the knobs and buttons ui_input.c */
#if FELUCCA_ROLL
enum { RV_ALL, RV_PRESS, RV_SLIDE, RV_BEND, RV_N };
static const char *const RV_NAME[RV_N] = {"ALL", "PRESS", "SLIDE", "GLIDE"};
static const char *const RQ_NAME[RQ_N] = {"OFF", "1/32", "1/16", "1/8", "1/4"};
static const char *const RL_NAME[RL_NMODE] = {"DUB", "REPLACE", "GESTURE"};
#define UR_ZOOMS 6u                                  /* 1 2 4 8 16 32 bars */
static struct {
    int16_t sel;                                     /* the note picked (-1 none) */
    uint16_t x0;                                     /* the view's first tick */
    uint8_t zoom, view, shape, hold, ran;            /* shape: NOTE's SHAPE row; hold: scrolled, not following */
} ur = {-1, 0, 2, RV_ALL, 0, 0, 0};
static int roll_load(void);                          /* (roll_store.c) */
static int roll_save(void);
static void draw_column(uint32_t c, const char *label, const char *val, const char *unit, uint16_t vc, int32_t ratio,
                        uint32_t icon);
static int roll_page_g(uint32_t g) { return g == GR_PROLL || g == GR_PNOTE || g == GR_PTAKE; }
static int roll_page(void) { return !ui.home && roll_page_g(cur_page()->graph); }
static int proll_page(void) { return !ui.home && cur_page()->graph == GR_PROLL; }
static uint32_t ur_vis(void) { return (16u << (ur.zoom % UR_ZOOMS)) * ROLL_TPS; }   /* ticks in view */
static int ur_ok(void)                               /* a note picked (a note deleted, the take loaded: none) */
{
    if (roll_rs.drop) {
        roll_rs.drop = 0;
        ur.sel = -1;
    }
    return ur.sel >= 0 && (uint32_t)ur.sel < roll.h.n;
}
static uint32_t ur_key(uint32_t i) { return (uint32_t)roll.note[i].start << 16 | (uint32_t)roll.note[i].note << 8 | i; }
static void ur_note_name(char *b, uint32_t n)
{
    str_cpy(b, N_NOTE[n % 12u], 4);
    fmt_int(b + str_len(b), (int32_t)(n / 12u) - 1);
}

static void ur_delete(void)                          /* OCT- on ROLL: the note picked gone */
{
    char b[8];
    if (!ur_ok()) {
        ui_message("PICK A NOTE: KNOB 3");
        return;
    }
    ur_note_name(b, roll.note[ur.sel].note);
    roll_edit_begin();
    roll_del((uint32_t)ur.sel);
    roll_edit_end();
    ur.sel = -1;
    ui_say("NOTE DELETED", b);
}
static void ur_quant(void)                           /* OCT+ on ROLL: the note picked on the grid (none: all) */
{
    uint32_t i;
    if (ur_ok())
        roll_quantize((uint32_t)ur.sel);
    else if (!roll.h.n) {
        ui_message("NOTHING TO QUANTISE");
        return;
    } else
        for (i = 0; i < roll.h.n; i++)
            roll_quantize(i);
    ui_say(ur_ok() ? "NOTE QUANTISED" : "TAKE QUANTISED", RQ_NAME[roll.h.quant ? roll.h.quant % RQ_N : RQ_16]);
}
static void ur_save(void)
{
    int e = roll_save();
    ui_message(e == 0 ? "TAKE SAVED" : e == 1 ? "STOP TO SAVE" : "SAVE ERROR");
}
static void ur_revert(void)
{
    if (transport_busy()) {
        ui_message("STOP TO REVERT");
        return;
    }
    if (roll_load()) {
        ui_message("NO TAKE SAVED");
        return;
    }
    ur.sel = -1;
    ui_message("SAVED TAKE BACK");
}

/* ------------------------------------------------------------- the knobs --- */
static void ur_show_sel(void)                        /* the view onto the note picked */
{
    uint32_t s, v = ur_vis();
    if (!ur_ok())
        return;
    s = roll.note[ur.sel].start;
    if (s < ur.x0 || s >= (uint32_t)ur.x0 + v)
        ur.x0 = (uint16_t)(s / (4u * ROLL_TPS) * (4u * ROLL_TPS));   /* (on a beat) */
    if ((uint32_t)ur.x0 + v > roll_ticks())
        ur.x0 = (uint16_t)(roll_ticks() > v ? roll_ticks() - v : 0u);
    ur.hold = 1;
}
static void ur_pick(int32_t steps)                   /* the next / previous note in time (then pitch) order */
{
    uint32_t i, best, bk, ck;
    int found, any;
    if (!roll.h.n) {
        ur.sel = -1;
        return;
    }
    while (steps) {
        any = ur_ok();
        ck = any ? ur_key((uint32_t)ur.sel) : 0u;
        found = 0;
        best = 0;
        bk = 0;
        for (i = 0; i < roll.h.n; i++) {
            uint32_t k = ur_key(i);
            int after = !any || k > ck, before = !any || k < ck;
            if (steps > 0 ? after && (!found || k < bk) : before && (!found || k > bk)) {
                found = 1;
                best = i;
                bk = k;
            }
        }
        if (!found)
            break;
        ur.sel = (int16_t)best;
        steps += steps > 0 ? -1 : 1;
    }
    ur_show_sel();
}
static void roll_knob(uint32_t slot, int32_t steps)
{
    int32_t x;
    uint32_t v = ur_vis(), tt = roll_ticks();
    if (slot == 0u) {                                /* SCROLL: a beat a detent */
        x = (int32_t)ur.x0 + steps * (int32_t)(4u * ROLL_TPS);
        x = clamp(x, 0, tt > v ? (int32_t)(tt - v) : 0);
        ur.x0 = (uint16_t)x;
        ur.hold = 1;
    } else if (slot == 1u) {                         /* ZOOM: the bars in view (zoomed out: from a bar) */
        ur.zoom = (uint8_t)clamp((int32_t)ur.zoom + steps, 0, UR_ZOOMS - 1);
        v = ur_vis();
        ur.x0 = (uint16_t)(ur.x0 / (16u * ROLL_TPS) * (16u * ROLL_TPS));
        if ((uint32_t)ur.x0 + v > tt)
            ur.x0 = (uint16_t)(tt > v ? tt - v : 0u);
    } else if (slot == 2u) {
        ur_pick(steps);
    } else {
        ur.view = (uint8_t)clamp((int32_t)ur.view + steps, 0, RV_N - 1);
    }
}
static void rnote_knob(uint32_t slot, int32_t steps)
{
    roll_note_t *r;
    uint32_t i;
    if (!ur_ok()) {
        ui_message("PICK A NOTE ON ROLL");
        return;
    }
    i = (uint32_t)ur.sel;
    r = &roll.note[i];
    if (ur.shape) {                                  /* SHAPE: LIFT, then each gesture to a peak */
        if (slot == 0u) {
            roll_edit_begin();
            r->lift = (uint8_t)clamp((int32_t)r->lift + accel(EN_K1, steps, 127), 0, 127);
            roll_edit_end();
        } else if (slot < 3u) {
            roll_scale(i, slot - 1u,
                       (uint32_t)clamp((int32_t)roll_peak(i, slot - 1u) + accel(EN_K1 + slot, steps, 127), 0, 127));
        } else {                                     /* GLIDE: its peak in 0.1 semitones */
            uint32_t sm = roll_semis();
            int32_t t10 = (int32_t)((roll_peak(i, 2) * sm * 10u + 4096u) / 8192u);
            t10 = clamp(t10 + accel(EN_K4, steps, 120), 0, (int32_t)sm * 10);
            roll_scale(i, 2, (uint32_t)clamp(t10 * 8192 / ((int32_t)sm * 10), 0, 8191));
        }
        return;
    }
    roll_edit_begin();
    if (slot == 0u) {                                /* PITCH */
        int32_t n = clamp((int32_t)r->note + steps, 0, 127);
        if (n != r->note) {
            roll_quiet(i);
            r->note = (uint8_t)n;
            if (!song.playing)                        /* (heard) */
                aud_note = (uint32_t)(roll.h.trk % NPART + 1u) | (uint32_t)n << 8 | (uint32_t)r->strike << 16;
        }
    } else if (slot == 1u) {                         /* START: half a step a detent */
        int32_t s = clamp((int32_t)r->start + steps * (int32_t)(ROLL_TPS / 2u), 0, (int32_t)roll_ticks() - 1);
        roll_quiet(i);
        r->start = (uint16_t)s;
        if ((uint32_t)r->start + r->len > ROLL_STEPS_MAX * ROLL_TPS)
            r->len = (uint16_t)(ROLL_STEPS_MAX * ROLL_TPS - r->start);
    } else if (slot == 2u) {                         /* LENGTH: half a step a detent */
        int32_t l = (int32_t)r->len + accel(EN_K3, steps, 128) * (int32_t)(ROLL_TPS / 2u);
        l = clamp(l, 1, (int32_t)(ROLL_STEPS_MAX * ROLL_TPS - r->start));
        roll_quiet(i);
        r->len = (uint16_t)l;
    } else {
        r->strike = (uint8_t)clamp((int32_t)r->strike + accel(EN_K4, steps, 126), 1, 127);
    }
    roll_edit_end();
}
static void rtake_knob(uint32_t slot, int32_t steps)
{
    int32_t d = steps > 0 ? 1 : -1;
    if (slot == 0u) {                                /* LENGTH: a bar a detent */
        roll_edit_begin();
        roll.h.steps = (uint16_t)clamp((int32_t)roll.h.steps + steps * 16, 16, (int32_t)ROLL_STEPS_MAX);
        roll_edit_end();
        if ((uint32_t)ur.x0 + ur_vis() > roll_ticks())
            ur.x0 = (uint16_t)(roll_ticks() > ur_vis() ? roll_ticks() - ur_vis() : 0u);
    } else if (slot == 1u) {
        roll.h.quant = (uint8_t)clamp((int32_t)roll.h.quant + steps, 0, RQ_N - 1);
        roll_touch();
    } else if (slot == 2u) {
        roll.h.mode = (uint8_t)clamp((int32_t)roll.h.mode + steps, 0, RL_NMODE - 1);
        roll_touch();
    } else {                                         /* COUNT-IN (GLO > REC's) */
        rec_set(1, (uint32_t)clamp((int32_t)rp_get(RL_F[1]) + d, 0, 2));
        settings_later();
    }
}
/* the knobs on the roll's pages; 1: they were the roll's */
static int ur_knob(uint32_t slot, int32_t steps)
{
    uint32_t g;
    if (!roll_page())
        return 0;
    if (!steps)
        return 1;
    roll_ready();
    g = cur_page()->graph;
    if (g == GR_PROLL)
        roll_knob(slot, steps);
    else if (g == GR_PNOTE)
        rnote_knob(slot, steps);
    else
        rtake_knob(slot, steps);
    return 1;
}
/* OCT- (up 0) / OCT+ (up 1) on the roll's pages; 1: taken */
static int ur_oct(uint32_t up)
{
    if (!roll_page())
        return 0;
    roll_ready();
    if (cur_page()->graph == GR_PTAKE) {
        if (up)
            ur_save();
        else
            ur_revert();
    } else if (up)
        ur_quant();
    else
        ur_delete();
    return 1;
}
/* EDIT on the roll's pages: ROLL opens NOTE, NOTE turns to its SHAPE and back; 1: taken */
static int ur_edit(void)
{
    uint32_t i;
    if (!roll_page() || cur_page()->graph == GR_PTAKE)
        return 0;
    if (cur_page()->graph == GR_PNOTE) {
        ur.shape ^= 1u;
        ui.force = 1;
        return 1;
    }
    for (i = 0; i < NPAGES; i++)
        if (PAGES[i].graph == GR_PNOTE) {
            ui.page = (uint8_t)i;
            page_entered();
            ui.force = 1;
            break;
        }
    return 1;
}

/* ------------------------------------------------------------- drawing --- */
/* a colour of the roll's own (amber, sky, white): GREY and MONO (gray, neutral) take `plain` from the palette */
static uint16_t ur_c(uint16_t rgb, uint16_t plain) { return ux.mono || ux.mid == ux.text ? plain : rgb; }
#define UR_AMBER ur_c(RGB(245, 183, 10), T_TEXT)
#define UR_SKY ur_c(RGB(90, 200, 255), T_MID)
#define UR_WHITE ur_c(RGB(255, 255, 255), T_TEXT)
static uint16_t ur_heat(uint32_t v)                  /* PRESS 0..127: dark red, the accent, amber */
{
    v = v > 127u ? 127u : v;
    return v < 64u ? ux_mix(ur_c(RGB(80, 18, 16), T_DIM), T_ACCENT, (int32_t)(v * 100u / 64u)) :
                     ux_mix(T_ACCENT, UR_AMBER, (int32_t)((v - 64u) * 100u / 63u));
}
static uint16_t ur_sky(uint32_t v)                   /* SLIDE 0..127 (VIEW SLIDE) */
{
    v = v > 127u ? 127u : v;
    return ux_mix(ur_c(RGB(16, 40, 60), T_BG), UR_SKY, (int32_t)(v * 100u / 127u));
}
/* gesture g (0 press, 1 slide, 2 bend) of r at x / w of its length, interpolated */
static int32_t ur_at(const roll_note_t *r, uint32_t g, int32_t x, int32_t w)
{
    int32_t q = w > 1 ? x * 15 * 256 / (w - 1) : 0, k = q >> 8, f = q & 255, a, b;
    if (k >= 15) {
        k = 14;
        f = 256;
    }
    a = g == 0u ? r->press[k] : g == 1u ? r->slide[k] : r->bend[k];
    b = g == 0u ? r->press[k + 1] : g == 1u ? r->slide[k + 1] : r->bend[k + 1];
    return a + (b - a) * f / 256;
}
/* the rows shown: the take's lowest .. highest note (and the fingers'), at least an octave, at most 48 */
static void ur_range(uint32_t *lo, uint32_t *hi)
{
    uint32_t i, a = 127, b = 0, m;
    for (i = 0; i < roll.h.n; i++) {
        a = roll.note[i].note < a ? roll.note[i].note : a;
        b = roll.note[i].note > b ? roll.note[i].note : b;
    }
    for (i = 0; i < ROLL_FING; i++)
        if (rfing[i].on) {
            a = rfing[i].note < a ? rfing[i].note : a;
            b = rfing[i].note > b ? rfing[i].note : b;
        }
    if (a > b) {
        a = 54;
        b = 66;
    }
    while (b - a < 11u) {
        b += b < 127u;
        if (b - a < 11u)
            a -= a > 0u;
    }
    if (b - a > 47u) {                              /* too many: around the note picked */
        m = ur_ok() ? roll.note[ur.sel].note : (a + b) / 2u;
        a = m > 24u ? m - 24u : 0u;
        a = a + 47u > 127u ? 80u : a;
        b = a + 47u;
    }
    *lo = a;
    *hi = b;
}
typedef struct {
    int32_t gx, gy, gw, gh, rh;                      /* the grid, a row's height */
    uint32_t lo, hi, x0, vis;
} ur_lay_t;
static int32_t ur_x(const ur_lay_t *L, uint32_t t)
{
    return L->gx + (int32_t)((int64_t)((int32_t)t - (int32_t)L->x0) * L->gw / (int32_t)L->vis);
}
static int32_t ur_y(const ur_lay_t *L, uint32_t n)   /* a row's top: the rows share the grid's height */
{
    return L->gy + (int32_t)(L->hi - n) * L->gh / (int32_t)(L->hi - L->lo + 1u);
}
/* note r as a bar: its PRESS (VIEW) the colour, the strike cap, the lift's point, SLIDE ticks, the GLIDE line */
static void ur_bar(const ur_lay_t *L, const roll_note_t *r, int sel)
{
    int32_t x0 = ur_x(L, r->start), x1 = ur_x(L, (uint32_t)r->start + r->len), y = ur_y(L, r->note), h = L->rh - 1, w, x,
            tail, sm = (int32_t)roll_semis(), py = 0, lx = 0, y0c;
    int plain = (r->flags & RF_PLAIN) != 0, glide;
    if (x1 <= L->gx || x0 >= L->gx + L->gw)
        return;
    x1 = x1 > x0 + 1 ? x1 : x0 + 2;
    w = x1 - x0;
    h = h < 1 ? 1 : h;
    y0c = y;
    tail = h >= 4 ? (w / 4 < h / 2 ? w / 4 : h / 2) * (128 - (int32_t)r->lift) / 128 + 1 : 0;   /* slow lift: long point */
    glide = !plain && roll_peak_ptr(r, 2) * sm >= 4096u;       /* (half a semitone or more: the bar rides its pitch) */
    for (x = 0; x < w; x++) {
        int32_t xx = x0 + x, inset = 0, hh, yo = 0;
        uint16_t c;
        if (xx < L->gx || xx >= L->gx + L->gw)
            continue;
        if (tail && x >= w - tail)                  /* the lift: the bar's end pointed */
            inset = (x - (w - tail) + 1) * (h / 2) / tail;
        hh = h - 2 * inset;
        if (glide) {                                 /* a glide: this column on the row it sounds at (in the grid) */
            yo = -ur_at(r, 2, x, w) * sm * L->rh / 8192;
            yo = clamp(y + yo, L->gy, L->gy + L->gh - h) - y;
        }
        c = plain ? T_THEME : ur.view == RV_SLIDE ? ur_sky((uint32_t)ur_at(r, 1, x, w)) :
            ur.view == RV_BEND ? ux_mix(T_RAISE, T_THEME, 40) : ur_heat((uint32_t)ur_at(r, 0, x, w));
        cv_rect(xx, y + yo + inset, 1, hh > 0 ? hh : 1, c);
        if ((ur.view == RV_ALL || ur.view == RV_SLIDE) && !plain && h >= 5 && x % 4 == 2) {
            int32_t s = ur_at(r, 1, x, w) * (h / 2) / 127;   /* SLIDE: a tick from the top, as high as it */
            cv_rect(xx, y + yo + inset, 1, s > 0 ? s : 1, ur.view == RV_SLIDE ? T_TEXT : UR_SKY);
        }
        if (x == 0)
            y0c = y + yo;
    }
    if (x0 >= L->gx)                                /* the STRIKE: a cap, brighter the harder */
        cv_rect(x0, y0c, w > 3 ? 2 : 1, h, ux_mix(T_RAISE, UR_WHITE, 35 + (int32_t)r->strike * 65 / 127));
    if ((ur.view == RV_ALL || ur.view == RV_BEND) && !plain) {   /* GLIDE: a white line over the rows */
        for (x = 0; x < w + 1; x += 2) {
            int32_t xc = x < w ? x : w - 1, b = ur_at(r, 2, xc, w), yy = y + h / 2 - b * sm * L->rh / 8192;
            yy = clamp(yy, L->gy, L->gy + L->gh - 1);
            if (x && x0 + xc > L->gx && x0 + lx < L->gx + L->gw)
                cv_line(x0 + lx < L->gx ? L->gx : x0 + lx, py, x0 + xc >= L->gx + L->gw ? L->gx + L->gw - 1 : x0 + xc, yy,
                        UR_WHITE);
            py = yy;
            lx = xc;
        }
    }
    if (sel) {                                      /* picked: a frame around it */
        cv_frame(x0 - 1, y - 1, w + 2, h + 2, T_TEXT);
        if (h >= 6)
            cv_frame(x0 - 2, y - 2, w + 4, h + 4, T_ACCENT);
    }
}
#define UR_LINK ur_c(RGB(255, 210, 63), T_ACCENT)
/* the note after note i that its GLIDE lands on (roll_joined), else -1 */
static int32_t ur_link(uint32_t i, int32_t sm)
{
    uint32_t j;
    (void)sm;
    for (j = 0; j < roll.h.n; j++)
        if (roll_joined(&roll.note[i], &roll.note[j]))
            return (int32_t)j;
    return -1;
}
/* the glide connectors: a's last run of GLIDE points heading to the note it lands on, yellow, a dot where it lands */
static void ur_links(const ur_lay_t *L)
{
    int32_t sm = (int32_t)roll_semis(), h = L->rh - 1, bi, k, k0, dir, big, px = 0, py = 0;
    uint32_t i;
    h = h < 1 ? 1 : h;
    for (i = 0; i < roll.h.n; i++) {
        const roll_note_t *a = &roll.note[i], *b;
        uint32_t end = (uint32_t)a->start + a->len;
        if (end < L->x0 || a->start >= L->x0 + L->vis || (bi = ur_link(i, sm)) < 0)
            continue;
        b = &roll.note[bi];
        dir = a->bend[15] > a->bend[14] ? 1 : a->bend[15] < a->bend[14] ? -1 : 0;
        big = (a->bend[15] - a->bend[14]) * dir * 6 / 10;
        for (k0 = 14; k0 > 0 && dir && (a->bend[k0] - a->bend[k0 - 1]) * dir >= big; k0--)
            ;
        for (k = k0; k <= 15; k++) {
            int32_t x = ur_x(L, a->start + (uint32_t)a->len * (uint32_t)k / 15u),
                    y = clamp(ur_y(L, a->note) + h / 2 - a->bend[k] * sm * L->rh / 8192, L->gy, L->gy + L->gh - 1);
            if (k > k0 && x > L->gx && px < L->gx + L->gw)
                cv_line_t(px < L->gx ? L->gx : px, py, x >= L->gx + L->gw ? L->gx + L->gw - 1 : x, y, UR_LINK, 2);
            px = x;
            py = y;
        }
        if (px >= L->gx && px < L->gx + L->gw - 2) {
            int32_t yb = clamp(ur_y(L, b->note) + h / 2 - b->bend[0] * sm * L->rh / 8192, L->gy + 1, L->gy + L->gh - 2);
            cv_rect(px - 1, yb - 1, 3, 3, UR_LINK);
        }
    }
}
static void ur_follow(void)                         /* playing: the view follows the playhead (but scrolled) */
{
    uint32_t v = ur_vis();
    if (roll_rs.run && !ur.ran)
        ur.hold = 0;
    ur.ran = roll_rs.run;
    if (!roll_rs.run || ur.hold)
        return;
    if (roll_rs.tick < ur.x0 || roll_rs.tick >= (uint32_t)ur.x0 + v)
        ur.x0 = (uint16_t)(roll_rs.tick / v * v);
}
static void ur_layout(ur_lay_t *L, int32_t H)
{
    ur_range(&L->lo, &L->hi);
    L->gx = 4;
    L->gy = 18;
    L->gw = 232;
    L->rh = (H - L->gy - 2) / (int32_t)(L->hi - L->lo + 1u);
    L->rh = L->rh < 2 ? 2 : L->rh;
    L->gh = H - L->gy - 2 > L->rh * (int32_t)(L->hi - L->lo + 1u) ? H - L->gy - 2 : L->rh * (int32_t)(L->hi - L->lo + 1u);
    L->x0 = ur.x0;
    L->vis = ur_vis();
}
/* ROLL: the tab (the knobs), the rows, the beats and bars, past the LENGTH shaded, the notes, the fingers recording,
 * the playhead */
static void roll_paint(int32_t oy, int32_t H)
{
    ur_lay_t L;
    char b[4][16];
    uint32_t c, n, i, hot = ui.hot_t ? ui.hot_col + 1u : 0u, bars, tt = roll_ticks(), step;
    uint16_t row = T_RAISE, crow = ux_mix(T_RAISE, T_MID, 18), past = ux_mix(T_BG, T_RAISE, 35);
    cv_oy = oy;
    ur_layout(&L, H);
    cv_rect(0, 0, 240, H, T_BG);
    str_cpy(b[0], "BAR ", 16);                       /* the tab: each knob */
    fmt_int(b[0] + 4, (int32_t)(ur.x0 / (16u * ROLL_TPS)) + 1);
    bars = L.vis / (16u * ROLL_TPS);
    fmt_int(b[1], (int32_t)bars);
    str_cpy(b[1] + str_len(b[1]), bars == 1u ? " BAR" : " BARS", 8);
    if (ur_ok()) {
        ur_note_name(b[2], roll.note[ur.sel].note);
    } else {
        fmt_int(b[2], (int32_t)roll.h.n);
        str_cpy(b[2] + str_len(b[2]), roll.h.n == 1u ? " NOTE" : " NOTES", 8);
    }
    str_cpy(b[3], RV_NAME[ur.view % RV_N], 16);
    for (c = 0; c < 4u; c++) {
        GFX_HOOK_ALIGN(60 * (int32_t)c, 0, 60 * (int32_t)c + 60, 0, AL_H, "roll tab centred");
        cv_text_in(60 * (int32_t)c, 2, 60, &AF_S, b[c], hot == c + 1u ? T_ACCENT : c == 2u && ur_ok() ? T_THEME : T_MID,
                   T_BG);
    }
    for (n = L.lo; n <= L.hi; n++)                  /* the rows: the Cs lighter */
        cv_rect(L.gx, ur_y(&L, n), L.gw, (n > L.lo ? ur_y(&L, n - 1u) : L.gy + L.gh) - ur_y(&L, n) - (L.rh > 3),
                n % 12u ? row : crow);
    step = L.vis <= 32u * ROLL_TPS ? ROLL_TPS : L.vis <= 128u * ROLL_TPS ? 4u * ROLL_TPS : 16u * ROLL_TPS;
    for (i = (L.x0 + step - 1u) / step * step; i < L.x0 + L.vis; i += step)   /* the steps, beats, bars */
        cv_rect(ur_x(&L, i), L.gy, 1, L.gh, i % (16u * ROLL_TPS) == 0u ? T_MID : i % (4u * ROLL_TPS) == 0u ? T_LINE : T_BG);
    if (L.x0 + L.vis > tt)                          /* past the LENGTH */
        cv_rect(ur_x(&L, tt), L.gy, L.gw - (ur_x(&L, tt) - L.gx), L.gh, past);
    for (i = 0; i < roll.h.n; i++)
        if (roll.note[i].note >= L.lo && roll.note[i].note <= L.hi && (int32_t)i != ur.sel)
            ur_bar(&L, &roll.note[i], 0);
    if (ur_ok() && roll.note[ur.sel].note >= L.lo && roll.note[ur.sel].note <= L.hi)
        ur_bar(&L, &roll.note[ur.sel], 1);
    if (ur.view == RV_ALL || ur.view == RV_BEND)
        ur_links(&L);
    for (i = 0; i < ROLL_FING; i++)                 /* the fingers recording, to the playhead */
        if (rfing[i].on && rfing[i].note >= L.lo && rfing[i].note <= L.hi && roll_rs.tick >= rfing[i].start) {
            int32_t x0 = ur_x(&L, rfing[i].start), x1 = ur_x(&L, roll_rs.tick);
            x0 = x0 < L.gx ? L.gx : x0;
            x1 = x1 > L.gx + L.gw ? L.gx + L.gw : x1;
            if (x1 > x0 - 2)
                cv_rect(x0, ur_y(&L, rfing[i].note), x1 - x0 + 2, L.rh - 1, T_REC);
        }
    if (roll_rs.run && roll_rs.tick >= L.x0 && roll_rs.tick < L.x0 + L.vis)   /* the playhead */
        cv_rect(ur_x(&L, roll_rs.tick), L.gy, 2, L.gh, T_TEXT);
    if (!roll.h.n && !roll_rs.run) {                     /* an empty take: how to record one */
        GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H, "roll hint centred");
        cv_text_in(0, L.gy + L.gh / 2 - 18, 240, &AF_M, "EMPTY TAKE", T_TEXT, row);
        cv_text_in(0, L.gy + L.gh / 2 + 4, 240, &AF_S, "ARM REC, PLAY, PLAY THE KEYS", T_MID, row);
    }
    cv_oy = 0;
}
static uint32_t ur_sig(void)
{
    ur_lay_t L;
    uint32_t h = roll_rs.gen * 2654435761u, i;
    ur_layout(&L, 172);
    h = (h ^ ((uint32_t)(ur.sel + 1) | (uint32_t)ur.x0 << 8 | (uint32_t)ur.zoom << 24 | (uint32_t)ur.view << 28)) * 16777619u;
    h = (h ^ (ur.shape + 2u * roll_rs.saved + 4u * roll_rs.dirty + 8u * roll_rs.full + 16u * roll_rs.rec + 32u * roll_rs.run)) * 16777619u;
    h = (h ^ (roll.h.n | (uint32_t)roll.h.steps << 9 | (uint32_t)roll.h.quant << 19 | (uint32_t)roll.h.mode << 22)) * 16777619u;
    h = (h ^ ((ui.hot_t ? ui.hot_col + 1u : 0u) | rp_get(RL_F[1]) << 4 | (uint32_t)song.g[G_ROUTE] << 8)) * 16777619u;
    if (roll_rs.run)                                      /* the playhead: where it is drawn (ROLL, TAKE's overview) */
        h = (h ^ ((uint32_t)ur_x(&L, roll_rs.tick) | (roll_rs.tick * 228u / roll_ticks()) << 12)) * 16777619u;
    for (i = 0; i < ROLL_FING; i++)
        if (rfing[i].on)
            h = (h ^ (rfing[i].note + 131u * rfing[i].start)) * 16777619u;
    return h;
}
static void roll_full(void)                          /* ROLL: the page, in two halves (CV_MAX) */
{
    static uint32_t sig;
    int32_t H = foot_y() - Y_LABEL - 2, h1 = H / 2;
    uint32_t h;
    roll_ready();
    ur_follow();
    h = ur_sig() ^ (uint32_t)H * 40503u;
    if (!ui.force && h == sig)
        return;
    sig = h;
    cv_begin(240, (uint32_t)h1, T_BG);
    roll_paint(0, H);
    cv_blit(0, Y_LABEL);
    cv_begin(240, (uint32_t)(H - h1), T_BG);
    roll_paint(-h1, H);
    cv_blit(0, Y_LABEL + (uint32_t)h1);
}

/* the cards: NOTE (PITCH START LENGTH STRIKE; SHAPE: LIFT PRESS SLIDE GLIDE), TAKE (LENGTH QUANT MODE COUNT) */
static void ur_pos(char *b, uint32_t t)              /* a tick as bar.beat.step */
{
    fmt_int(b, (int32_t)(t / (16u * ROLL_TPS)) + 1);
    str_cpy(b + str_len(b), ".", 2);
    fmt_int(b + str_len(b), (int32_t)(t / (4u * ROLL_TPS) % 4u) + 1);
    str_cpy(b + str_len(b), ".", 2);
    fmt_int(b + str_len(b), (int32_t)(t / ROLL_TPS % 4u) + 1);
}
static void ur_len(char *b, uint32_t t)              /* ticks as steps, halves shown */
{
    fmt_int(b, (int32_t)(t / ROLL_TPS));
    if (t % ROLL_TPS >= ROLL_TPS / 2u)
        str_cpy(b + str_len(b), ".5", 3);
    else if (!(t / ROLL_TPS))
        str_cpy(b, "<1", 3);
}
static void rnote_cols(void)
{
    static const char *const L0[4] = {"PITCH", "START", "LENGTH", "STRIKE"}, *const L1[4] = {"LIFT", "PRESS", "SLIDE",
                                                                                                "GLIDE"};
    char v[16];
    const roll_note_t *r;
    uint32_t c, i;
    if (!ur_ok()) {
        for (c = 0; c < 4u; c++)
            draw_column(c, ur.shape ? L1[c] : L0[c], "--", "", T_DIM, -1, ICON_NONE);
        return;
    }
    i = (uint32_t)ur.sel;
    r = &roll.note[i];
    if (ur.shape) {
        uint32_t sm = roll_semis(), t10 = (roll_peak(i, 2) * sm * 10u + 4096u) / 8192u;
        fmt_int(v, r->lift);
        draw_column(0, "LIFT", v, r->lift < 40u ? "SLOW" : r->lift > 90u ? "FAST" : "", VAL(0u),
                    (int32_t)r->lift * 1000 / 127, ICON_NONE);
        for (c = 0; c < 2u; c++) {
            uint32_t p = roll_peak(i, c);
            fmt_int(v, (int32_t)(p * 100u / 127u));
            draw_column(c + 1u, L1[c + 1u], v, "%", (r->flags & RF_PLAIN) ? T_DIM : VAL(c + 1u), (int32_t)p * 1000 / 127,
                        ICON_NONE);
        }
        fmt_int(v, (int32_t)(t10 / 10u));
        str_cpy(v + str_len(v), ".", 2);
        fmt_int(v + str_len(v), (int32_t)(t10 % 10u));
        draw_column(3, "GLIDE", v, "ST", (r->flags & RF_PLAIN) ? T_DIM : VAL(3u), (int32_t)(t10 * 1000u / (sm * 10u)),
                    ICON_NONE);
        return;
    }
    ur_note_name(v, r->note);
    draw_column(0, "PITCH", v, "", VAL(0u), (int32_t)r->note * 1000 / 127, ICON_NONE);
    ur_pos(v, r->start);
    draw_column(1, "START", v, "", VAL(1u), (int32_t)(r->start * 1000u / roll_ticks()), ICON_NONE);
    ur_len(v, r->len);
    draw_column(2, "LENGTH", v, "STEPS", VAL(2u), -1, ICON_NONE);
    fmt_int(v, r->strike);
    draw_column(3, "STRIKE", v, "", VAL(3u), (int32_t)r->strike * 1000 / 127, ICON_NONE);
}
static void rtake_cols(void)
{
    char v[16];
    uint32_t cn = rp_get(RL_F[1]);
    fmt_int(v, roll.h.steps);                        /* (in steps: 16 a bar, a bar a detent, up to 512) */
    draw_column(0, "LENGTH", v, "STEPS", VAL(0u), (int32_t)roll.h.steps * 1000 / 512,
                ICON_NONE);
    draw_column(1, "QUANT", RQ_NAME[roll.h.quant % RQ_N], "", roll.h.quant ? VAL(1u) : T_DIM, (int32_t)roll.h.quant * 250,
                ICON_NONE);
    draw_column(2, "MODE", RL_NAME[roll.h.mode % RL_NMODE], "", VAL(2u), (int32_t)roll.h.mode * 500, ICON_X_REC);
    draw_column(3, "COUNT", rl_name(1, cn), "", cn ? VAL(3u) : T_DIM, (int32_t)cn * 500, ICON_NONE);
}
static int ur_cols(void)                             /* 1: NOTE's or TAKE's cards drawn */
{
    if (ui.home || (cur_page()->graph != GR_PNOTE && cur_page()->graph != GR_PTAKE))
        return 0;
    roll_ready();
    if (cur_page()->graph == GR_PNOTE)
        rnote_cols();
    else
        rtake_cols();
    return 1;
}

/* the panel (or MENU > LARGE's strip), W x H from (3, 0): NOTE's three curves, TAKE's whole take */
static void graph_rnote(int32_t W, int32_t H)
{
    static const char *const NM[3] = {"GLIDE", "PRESS", "SLIDE"};
    const roll_note_t *r;
    int32_t lw = (W - 10) / 3, c, k, sm = (int32_t)roll_semis(), g = 1;
    if (!ur_ok()) {
        GFX_HOOK_ALIGN(3, 0, 3 + W, 0, AL_H, "note hint centred");
        cv_text_in(3, H / 2 - 8, W, &AF_S, "ON ROLL, KNOB 3 PICKS A NOTE", T_MID, T_SURF);
        return;
    }
    r = &roll.note[ur.sel];
    for (c = 0; c < 3; c++) {
        int32_t x0 = 7 + c * (lw + 2), y0 = 15, h = H - y0 - 4, px = 0, py = 0;
        uint16_t col = c == 0 ? UR_WHITE : c == 1 ? UR_AMBER : UR_SKY;
        int hot = ur.shape && ui.hot_t && ui.hot_col == (uint32_t)(c == 0 ? 3 : c);
        cv_text(x0 + 2, 1, &AF_S, NM[c], hot ? T_ACCENT : col);
        cv_rect(x0, y0, lw, h, T_BG);
        if (c == 0) {                                /* (GLIDE: around its middle, zoomed to the note's glide: +-g semitones) */
            char gb[16];
            int32_t pk = 0;
            for (k = 0; k < (int32_t)ROLL_PTS; k++)
                pk = r->bend[k] > pk ? r->bend[k] : -r->bend[k] > pk ? -r->bend[k] : pk;
            g = (pk * sm + 8191) / 8192;
            g = g < 1 ? 1 : g;
            fmt_int(gb, g);
            str_cpy(gb + str_len(gb), " ST", 4);
            cv_rect(x0, y0 + h / 2, lw, 1, T_LINE);
            GFX_HOOK_ALIGN(x0, 0, x0 + lw - 2, 0, AL_R, "glide zoom right");
            cv_text_r(x0 + lw - 2, 1, &AF_S, gb, T_MID, T_SURF);
        }
        for (k = 0; k < (int32_t)ROLL_PTS; k++) {
            int32_t v = c == 0 ? 64 + r->bend[k] * sm * 63 / (g * 8192) : c == 1 ? r->press[k] : r->slide[k];
            int32_t x = x0 + 2 + (lw - 5) * k / 15, y = y0 + h - 2 - clamp(v, 0, 127) * (h - 4) / 127;
            if (k)
                cv_line_t(px, py, x, y, col, 2);
            px = x;
            py = y;
        }
        if (r->flags & RF_PLAIN) {                   /* (a key: no gestures) */
            GFX_HOOK_ALIGN(x0, 0, x0 + lw, 0, AL_H, "key centred");
            cv_text_in(x0, y0 + h / 2 - 7, lw, &AF_S, "KEY", T_MID, T_BG);
        }
    }
}
static void graph_rtake(int32_t W, int32_t H)
{
    char b[32];
    uint32_t lo, hi, i, tt = roll_ticks();
    int32_t x0 = 7, y0 = 15, w = W - 8, h = H - y0 - 4, vx0, vx1;
    ur_range(&lo, &hi);
    fmt_int(b, (int32_t)roll.h.n);
    str_cpy(b + str_len(b), " / 192 NOTES", 14);
    cv_text(x0, 1, &AF_S, b, T_MID);
    cv_text_r(W - 1, 1, &AF_S, roll_rs.full ? "TAKE FULL" : roll_rs.dirty || !roll_rs.saved ? "NOT SAVED" : "SAVED",
              roll_rs.full ? T_REC : roll_rs.dirty || !roll_rs.saved ? T_ACCENT : T_THEME, T_SURF);
    cv_rect(x0, y0, w, h, T_BG);
    for (i = 16u * ROLL_TPS; i < tt; i += 16u * ROLL_TPS)   /* the bars */
        cv_rect(x0 + (int32_t)(i * (uint32_t)w / tt), y0, 1, h, T_LINE);
    for (i = 0; i < roll.h.n; i++) {
        const roll_note_t *r = &roll.note[i];
        uint32_t nn = r->note < lo ? lo : r->note > hi ? hi : r->note;
        int32_t x = x0 + (int32_t)((uint32_t)r->start * (uint32_t)w / tt),
                xe = x0 + (int32_t)(((uint32_t)r->start + r->len) * (uint32_t)w / tt),
                y = y0 + 1 + (int32_t)(hi - nn) * (h - 4) / (int32_t)(hi - lo + 1u);
        if (r->start >= tt)
            continue;
        xe = xe > x0 + w ? x0 + w : xe;
        cv_rect(x, y, xe - x > 1 ? xe - x : 1, h >= 40 ? 2 : 1,
                (int32_t)i == ur.sel ? T_TEXT : (r->flags & RF_PLAIN) ? T_THEME : ur_heat(r->press[4]));
    }
    vx0 = x0 + (int32_t)((uint32_t)ur.x0 * (uint32_t)w / tt);   /* the view on ROLL */
    vx1 = x0 + (int32_t)(((uint32_t)ur.x0 + ur_vis() < tt ? (uint32_t)ur.x0 + ur_vis() : tt) * (uint32_t)w / tt);
    cv_frame(vx0, y0, vx1 - vx0 > 2 ? vx1 - vx0 : 2, h, T_MID);
    if (roll_rs.run)
        cv_rect(x0 + (int32_t)(roll_rs.tick * (uint32_t)w / tt), y0, 2, h, T_TEXT);
}
static void ur_graph(int32_t H)                     /* NOTE's or TAKE's panel (cv_oy 0, the panel from x 3) */
{
    roll_ready();
    if (cur_page()->graph == GR_PNOTE)
        graph_rnote(234, H);
    else
        graph_rtake(234, H);
}
#else
static int roll_page_g(uint32_t g) { (void)g; return 0; }
static int roll_page(void) { return 0; }
static int proll_page(void) { return 0; }
static int ur_cols(void) { return 0; }
static int ur_oct(uint32_t up) { (void)up; return 0; }
static int ur_edit(void) { return 0; }
static int ur_knob(uint32_t slot, int32_t steps) { (void)slot; (void)steps; return 0; }
static void roll_full(void) {}
static void ur_graph(int32_t H) { (void)H; }
static uint32_t ur_sig(void) { return 0; }
static void ur_save(void) {}
static void ur_revert(void) {}
#endif
