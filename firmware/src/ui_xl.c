/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork: MENU > DISPLAY > LARGE XL (included at the end of ui_draw.c), toned down: every screen is LARGE's (XL keeps
 * LARGE on, with the bold faces), and only a knob just turned on a value page or HOME (ui.hot_t, then held ~1 s) takes
 * the whole screen: the page's title small, that knob's name, its value big, the unit, a bar for where it stands. The
 * text is the existing faces drawn 2 .. 3 times their size (gfx.c cv_mag: each pixel a block; no new font in flash):
 * L (big figures and capitals) when every glyph is in it, else M. What the knob shows comes from the page's own
 * drawing: draw_columns runs with xl_cap.on, and draw_column hands each card's label, value, unit and gauge here
 * instead of drawing it. The screen is drawn as two 240 x 120 canvases (cv_oy), and again only when what it shows
 * changes; when the knob is let go the page is drawn whole again */
#define XL_HOLD 60u                                     /* frames the turned knob stays alone (~1 s at ~60 frames/s) */
static uint8_t xl_t, xl_col, xl_was;
static uint32_t xl_sig;

/* the face for s: L when it has every glyph and s no small letter (L folds them to capitals: "ms" is not "MS"), else M */
static const aafont_t *xl_face(const char *s)
{
    const char *p;
    for (p = s; *p; p++)
        if (*p >= 'a' && *p <= 'z')
            return &AF_M;
    return large_face_has(s) ? &AF_L : &AF_M;
}

/* s with its ink centred across x0 .. x0 + w, its capitals' top at y, at the largest size up to maxmag whose ink fits
 * w and whose capitals fit h rows; returns the size used */
static uint32_t xl_text(int32_t x0, int32_t w, int32_t y, int32_t h, const char *s, uint32_t maxmag, uint16_t fg,
                        uint16_t bg)
{
    const aafont_t *f = xl_face(s);
    int32_t b[4], iw, cy = f == &AF_L ? AF_L_CAP_Y : AF_M_CAP_Y, ch = f == &AF_L ? AF_L_CAP_H : AF_M_CAP_H;
    uint32_t m = maxmag;
    text_ink(f, s, b);
    iw = b[2] > b[0] ? b[2] - b[0] : 0;
    while (m > 1u && (iw * (int32_t)m > w || ch * (int32_t)m > h))
        m--;
    cv_mag = (uint8_t)m;
    cv_text_on(x0 + (w - iw * (int32_t)m) / 2 - b[0] * (int32_t)m, y - cy * (int32_t)m, f, s, fg, bg);
    cv_mag = 1;
    return m;
}

/* a gauge: a rounded track and its fill to ratio (0..1000; < 0 none) */
static void xl_gauge(int32_t x, int32_t y, int32_t w, int32_t h, int32_t ratio, uint16_t under)
{
    if (ratio < 0)
        return;
    if (ratio > 1000)
        ratio = 1000;
    cv_rrect(x, y, w, h, h / 2, T_LINE, under);
    if (ratio * w / 1000 >= h)
        cv_rrect(x, y, ratio * w / 1000, h, h / 2, T_THEME, T_LINE);
}

/* the knob just turned, alone: the page's title small, the knob's name, its value big (y: the capitals' top, then the
 * rows they may take) */
static void xl_paint_knob(void)
{
    const struct xl_col_s *k = &xl_cap.col[xl_col & 3u];
    char ti[24];
    if (ui.home)
        str_cpy(ti, "HOME", sizeof ti);
    else
        page_title(ti);
    xl_text(0, 240, 14, 16, ti, 1, T_MID, T_BG);
    xl_text(8, 224, 50, 36, k->label[0] ? k->label : "-", 2, T_TEXT, T_BG);
    xl_text(8, 224, 108, 66, k->val[0] ? k->val : "-", 3, T_ACCENT, T_BG);
    if (k->unit[0])
        xl_text(8, 224, 186, 16, k->unit, 1, T_MID, T_BG);
    xl_gauge(24, 214, 192, 8, k->ratio, T_BG);
}

/* the whole screen: paint into the top half, then the bottom half */
static void xl_screen(void (*paint)(void))
{
    cv_begin(240, 120, T_BG);
    cv_oy = 0;
    paint();
    cv_blit(0, 0);
    cv_begin(240, 120, T_BG);
    cv_oy = -120;
    paint();
    cv_blit(0, 120);
    cv_oy = 0;
}

/* the frame in XL (ui_draw_page): 1 = drawn (the page's own drawing skipped), 0 = not an XL screen now */
static int xl_draw(void)
{
    uint32_t c, sig;
    if (!(ui_xl & 1u) || !(ui_prefs & PREF_LARGE))
        xl_t = 0;
    else if (ui.hot_t) {                                /* a knob turned: it alone, held a while after */
        xl_col = ui.hot_col & 3u;
        xl_t = XL_HOLD;
    } else if (xl_t) {
        xl_t--;
    }
    if (!xl_t || (!ui.home && large_kind() != LK_TALL)) {
        if (xl_was) {                                   /* the knob let go: the page drawn whole again */
            xl_was = 0;
            ui.force = 1;
        }
        return 0;
    }
    memset(&xl_cap, 0, sizeof xl_cap);
    xl_cap.on = 1;
    draw_columns();
    xl_cap.on = 0;
    sig = xl_col * 977u + song.sel * 131u + (uint32_t)ui.page * 7919u + (ui.home ? 1u : 0u);
    for (c = 0; c < 4u; c++)
        sig = str_hash(str_hash(str_hash(sig + (uint32_t)xl_cap.col[c].ratio, xl_cap.col[c].label), xl_cap.col[c].val),
                       xl_cap.col[c].unit);
    if (!xl_was || ui.force || sig != xl_sig)
        xl_screen(xl_paint_knob);
    xl_sig = sig;
    xl_was = 1;
    return 1;
}
