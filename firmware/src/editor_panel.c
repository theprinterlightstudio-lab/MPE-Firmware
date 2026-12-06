/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: PANEL (cmd 84), the FM-1 as the Virtual FM-1's controller (web/emu/index.html). Included by editor.c.
 *   F0 7D 46 4C 54 01 F7     stream on (send it again within PANEL_KEEP_MS to keep it on; the page sends it every second)
 *   F0 7D 46 4C 54 00 F7     stream off
 * Reply / push:  F0 7D 46 4C 54 op b0 b1 k0 k1 k2 k3 e0..e6 F7
 *   op 1 the reply (the state now), 2 a push (something changed)
 *   b0 b1   the buttons held, by label (panel.c B_FX .. B_OCTUP: bit i = label i), 7 bits each
 *   k0..k3  the keys held (bit n = key n, F3 .. G5), 7 bits each
 *   e0..e6  the detents turned since the last frame per knob (SELECT ALGORITHM PRESETS KNOB 1..4), + 64
 *   F0 7D 46 4C 54 03 b0 b1 k0 k1 k2 k3 e0..e6 F7     from the page: its own buttons and keys held, its knobs turned
 *   (the same fields): pressed on the FM-1 as if by hand, so both stay in step and the FM-1 keeps (saves) what changed;
 *   these are not sent back. Let go when the stream stops.
 * MASTER is not sent: the page keeps its own volume. The FM-1 itself carries on as usual (its keys still play it and
 * go out as notes: the page ignores the FM-1's channel messages while the stream is on). */
enum { ED_PANEL = 84 };
#define PANEL_KEEP_MS 3000u
static struct {
    uint8_t on;
    uint32_t last_ms, btn, keys, in_btn, in_keys;      /* in_: what the page holds (op 3), by label / key */
} edp;
#ifndef FM1_INPUT_INJECT                                    /* (the host tests, the Virtual FM-1 itself: none) */
static uint32_t fm1_inject_btn, fm1_inject_notes;
static void fm1_enc_add(uint32_t e, int32_t n) { (void)e; (void)n; }
#endif
static void edp_inject(uint32_t btn, uint32_t keys)
{
    uint32_t b, m = 0;
    for (b = 0; b < NB; b++)
        if (btn & (1u << b))
            m |= 1u << panel.btn[b];
    edp.in_btn = btn;
    edp.in_keys = keys;
    fm1_inject_btn = m;
    fm1_inject_notes = keys;
}
static void edp_off(void)
{
    edp.on = 0;
    panel_remote_on = 0;
    memset(panel_remote, 0, sizeof panel_remote);
    memset(panel_echo, 0, sizeof panel_echo);
    edp_inject(0, 0);
}

static uint32_t edp_buttons(void)                          /* the buttons held, by label */
{
    uint32_t b, m = 0, raw = fm1_in.buttons;
    for (b = 0; b < NB; b++)
        if (raw & (1u << panel.btn[b]))
            m |= 1u << b;
    return m & ~edp.in_btn;                                 /* (the page's own: not sent back) */
}
static void edp_fill(uint32_t op, uint32_t btn, uint32_t keys)   /* after ed_begin(ED_PANEL) */
{
    uint32_t i;
    ed_b(op);
    ed_b(btn); ed_b(btn >> 7);
    ed_b(keys); ed_b(keys >> 7); ed_b(keys >> 14); ed_b(keys >> 21);
    for (i = 0; i < NE; i++) {
        int32_t s = panel_remote[i];
        s = s < -63 ? -63 : s > 63 ? 63 : s;
        panel_remote[i] = (int8_t)(panel_remote[i] - s);
        ed_b((uint32_t)(s + 64));
    }
}
static uint32_t edp_rd(const uint8_t *a, uint32_t n)       /* n 7-bit bytes, LSB first */
{
    uint32_t v = 0, i;
    for (i = 0; i < n; i++)
        v |= (uint32_t)(a[i] & 0x7Fu) << (7u * i);
    return v;
}
static int ed_panel_handle(uint32_t cmd, const uint8_t *a, uint32_t na)
{
    uint32_t i;
    if (cmd != ED_PANEL)
        return 0;
    if (na >= 14u && a[0] == 3u) {                          /* the page's panel */
        if (!edp.on) {
            ed_b(0);
            return 1;
        }
        edp.last_ms = fm1_ms;
        edp_inject(edp_rd(a + 1, 2) & ((1u << NB) - 1u), edp_rd(a + 3, 4) & 0x7FFFFFFu);
        for (i = 0; i < NE; i++) {
            int32_t d = (int32_t)a[7u + i] - 64, e = panel_echo[i] + d;
            if (!d)
                continue;
            panel_echo[i] = (int8_t)(e > 100 ? 100 : e < -100 ? -100 : e);
            fm1_enc_add(panel.enc[i], d * panel.dir[i]);
        }
        ed_n = 0;                                           /* (no reply: the push carries the FM-1's) */
        return -1;
    }
    if (!(na && a[0] == 1u)) {
        edp_off();
        ed_b(0);
        return 1;
    }
    edp.on = 1;
    panel_remote_on = 1;
    edp.last_ms = fm1_ms;
    edp.btn = edp_buttons();
    edp.keys = fm1_in.notes & 0x7FFFFFFu & ~edp.in_keys;
    edp_fill(1, edp.btn, edp.keys);
    return 1;
}
/* from ed_service: a push when a button, a key or a knob moved; off when the page stopped asking */
static void ed_panel_service(void)
{
    uint32_t btn, keys, i, moved = 0;
    if (!edp.on)
        return;
    if (fm1_ms - edp.last_ms > PANEL_KEEP_MS) {
        edp_off();
        return;
    }
    btn = edp_buttons();
    keys = fm1_in.notes & 0x7FFFFFFu & ~edp.in_keys;
    for (i = 0; i < NE; i++)
        moved |= panel_remote[i] != 0;
    if (btn != edp.btn || keys != edp.keys || moved) {
        edp.btn = btn;
        edp.keys = keys;
        ed_begin(ED_PANEL);
        edp_fill(2, btn, keys);
        ed_send();
    }
}
