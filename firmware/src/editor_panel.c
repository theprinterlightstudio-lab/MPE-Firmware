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
 *   F0 7D 46 4C 54 01 01 F7  the same, and the FM-1's state too (op 5, below): the page keeps the Virtual FM-1 in step
 * MASTER is not sent: the page keeps its own volume. The FM-1 itself carries on as usual (its keys still play it and
 * go out as notes: the page ignores the FM-1's channel messages while the stream is on). */
enum { ED_PANEL = 84 };
#define PANEL_KEEP_MS 3000u
#define EDP_NSEC 10u
#define EDP_EVERY_MS 20u
static struct {
    uint8_t on, st, rr;                                 /* st: the page asked for the state (84 01 01) */
    uint32_t last_ms, btn, keys, in_btn, in_keys;      /* in_: what the page holds (op 3), by label / key */
    uint32_t st_ms, sent, h[EDP_NSEC];                 /* the state sections: sent = bit per section sent, h its hash */
    uint8_t face;                                       /* the Stream Deck plugin asked for the face (84 01 02): op 7 */
    uint32_t face_ms, face_h;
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
    edp.on = edp.st = edp.face = 0;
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

/* ---- the state (op 5): the FM-1 is the master, the Virtual FM-1 follows ----
 *   F0 7D 46 4C 54 05 sec payload F7, sent when a section changed (and all of them when the stream starts, or on
 *   84 06: send everything again). The page passes them on to the Virtual FM-1, whose firmware takes them (edp_take):
 *   sec 0       the screen: HOME, the page, the menu, the layer, the track selected, the pages each family showed last..
 *   sec 1..4    track sec-1's sound: engine, preset, user slot, FM6 slot, its P_COUNT values (14 bit)
 *   sec 5       the globals: song.g, the GLOBAL gesture curves, BEND RANGE, playing, MIDI IN ports, the MIDI routing
 *   sec 6..9    track sec-6's curves and (FM6) its patch, with its engine and preset (8-bit bytes packed 7 + 1) */
#ifdef HAVE_GEST_ROW
#define EDP_GROW gest_row
#else
static uint8_t edp_grow;                                /* (a build without the gesture pages: the host tests) */
#define EDP_GROW edp_grow
#endif
static void edp_pack(const uint8_t *p, uint32_t n) { ed_bk_pack(p, n); }
static void edp_sec(uint32_t sec)                       /* sec's payload, after ed_b(5) ed_b(sec) */
{
    uint32_t i;
    if (sec == 0u) {
        ed_b(ui.home); ed_b(ui.page); ed_b(ui.menu); ed_b(ui.menu_sel); ed_b(ui.layer); ed_b(ui.lock);
        ed_b(song.sel); ed_b(EDP_GROW); ed_b(ui.bank); ed_b(ui.cursor); ed_b(ui.uslot); ed_b(ui.song_row);
        ed_b(ui.song_trk); ed_b(ui.confirm); ed_b(ui.act); ed_b(FAM_COUNT);
        for (i = 0; i < FAM_COUNT; i++)
            ed_b(ui.fam_last[i]);
    } else if (sec <= NTRK) {
        const track_t *t = &trk[sec - 1u];
        ed_b(t->eng_req); ed_b(t->preset); ed_b(t->user); ed_b(fm6_slot[sec - 1u]);
        for (i = 0; i < P_COUNT; i++)
            ed_v(motion_base_value(t, i));
    } else if (sec == NTRK + 1u) {
        for (i = 0; i < G_COUNT; i++)
            ed_v(song.g[i]);
        ed_b(mpe_bend); ed_b(song.playing != 0); ed_b(midi_in_ports); ed_b(midip_route);
        edp_pack(mpe_gest_glob, GEST_BYTES);
        edp_pack(song.mch, NTRK);
    } else {
        uint32_t tr = sec - NTRK - 2u;
        ed_b(trk[tr].eng_req); ed_b(trk[tr].preset);
        edp_pack(mpe_gest[tr], GEST_BYTES);
        if (trk[tr].eng_req == ENGI_FM6)
            edp_pack(fm6_patch[tr], FP_SIZE + 1u);
    }
}
static uint32_t edp_hash(void)
{
    uint32_t i, h = 2166136261u;
    for (i = 5; i < ed_n; i++)
        h = (h ^ ed_out[i]) * 16777619u;
    return h;
}
static void edp_state(void)                             /* ed_panel_service: the sections that changed (a few a call) */
{
    uint32_t k, n = 0;
    if (!edp.st || fm1_ms - edp.st_ms < EDP_EVERY_MS)
        return;
    edp.st_ms = fm1_ms;
    for (k = 0; k < EDP_NSEC && n < 3u; k++) {
        uint32_t sec = (edp.rr + k) % EDP_NSEC, h;
        if (!ed_room())
            break;
        ed_begin(ED_PANEL);
        ed_b(5); ed_b(sec);
        edp_sec(sec);
        h = edp_hash();
        if ((edp.sent >> sec & 1u) && h == edp.h[sec]) {
            ed_n = 0;
            continue;
        }
        edp.h[sec] = h;
        edp.sent |= 1u << sec;
        ed_send();
        n++;
        edp.rr = (uint8_t)((sec + 1u) % EDP_NSEC);
    }
}
/* the Virtual FM-1's side: take a section (as the FM-1 sent it) */
static void edp_sound(uint32_t tr, uint32_t eng, uint32_t pre)
{
    track_t *t = &trk[tr];
    if (eng >= NENGINES)
        return;
    if (t->eng_req != eng)
        set_engine_of(t, eng);
    if (t->preset != pre)
        apply_preset_to(t, pre);
}
static void edp_take(uint32_t sec, const uint8_t *a, uint32_t na)
{
    uint32_t i;
    uint8_t b[FP_SIZE + 1u];
    if (sec == 0u) {
        uint32_t nf = na > 15u ? a[15] : 0u, moved;
        if (na < 16u || nf != FAM_COUNT || na < 16u + nf || a[1] >= NPAGES)
            return;
        moved = ui.page != a[1] || ui.home != a[0];
        if (a[6] < NTRK && a[6] != song.sel) {
            track_select(a[6]);
            sync_reload = 1;
        }
        ui.home = a[0]; ui.page = a[1]; ui.menu = a[2]; ui.menu_sel = a[3]; ui.layer = a[4]; ui.lock = a[5];
        EDP_GROW = a[7]; ui.bank = a[8]; ui.cursor = a[9]; ui.uslot = a[10]; ui.song_row = a[11];
        ui.song_trk = a[12]; ui.confirm = a[13];
        for (i = 0; i < FAM_COUNT; i++)
            ui.fam_last[i] = a[16u + i] < NPAGES ? a[16u + i] : 0u;
        if (moved) {
            if (ui.home)
                go_home();
            else
                page_entered();
        }
        ui.act = a[14];
        ui.force = 1;
    } else if (sec <= NTRK) {
        track_t *t = &trk[sec - 1u];
        if (na < 4u + 2u * P_COUNT)
            return;
        edp_sound(sec - 1u, a[0], a[1]);
        t->user = a[2];
        if (t->eng_req == ENGI_FM6)
            fm6_slot[sec - 1u] = a[3];
        for (i = 0; i < P_COUNT; i++)
            t->p[i] = (int16_t)ed_rv(a + 4u + 2u * i);
        if (sec - 1u == song.sel)
            sync_reload = 1;
        ui.force = 1;
    } else if (sec == NTRK + 1u) {
        const uint8_t *q = a + 2u * G_COUNT;
        if (na < 2u * G_COUNT + 8u + GEST_BYTES)
            return;
        for (i = 0; i < G_COUNT; i++)
            song.g[i] = (int16_t)ed_rv(a + 2u * i);
        mpe_bend = q[0];
        if ((q[1] != 0) != (song.playing != 0))
            transport_req = q[1] ? 1u : 2u;
        midi_in_ports = q[2]; midip_route = q[3];
        if (ed_unpack7(q + 4, 4u + GEST_BYTES, b, GEST_BYTES) == GEST_BYTES)   /* (24 bytes: 4 groups, 28 bytes) */
            memcpy(mpe_gest_glob, b, GEST_BYTES);
        if (na > 2u * G_COUNT + 8u + GEST_BYTES &&
            ed_unpack7(q + 8u + GEST_BYTES, na - 2u * G_COUNT - 8u - GEST_BYTES, b, NTRK) == NTRK)
            memcpy(song.mch, b, NTRK);
        ui.force = 1;
    } else if (sec < EDP_NSEC) {
        uint32_t tr = sec - NTRK - 2u, g = GEST_BYTES + 4u;       /* (24 bytes packed: 28) */
        if (na < 2u + g)
            return;
        edp_sound(tr, a[0], a[1]);
        if (ed_unpack7(a + 2, g, b, GEST_BYTES) == GEST_BYTES)
            memcpy(mpe_gest[tr], b, GEST_BYTES);
        if (a[0] == ENGI_FM6 && na > 2u + g && ed_unpack7(a + 2u + g, na - 2u - g, b, FP_SIZE + 1u) == FP_SIZE + 1u)
            fm6_set_patch(tr, b);
        if (tr == song.sel)
            sync_reload = 1;
        ui.force = 1;
    }
}
/* ---- the face (op 7): what the Stream Deck plugin shows when it plays the FM-1 itself (84 01 02 asks for it) ----
 *   F0 7D 46 4C 54 07 lb0 lb1 lb2 lk0..lk3 db0 db1 dk0..dk3 sel eng cat user playing name[16] engine[8]
 *                     4 x (label[10] val[10] unit[6] ratio+1 (2 x 7 bit, 0: none) dim) F7
 *   lb: the buttons lit by label (bit 14: PLAY's green), lk the keys lit, db / dk the dim glow; texts 7-bit, 0-padded.
 *   Sent when it changed, at most every EDP_FACE_MS. */
#define EDP_FACE_MS 50u
#ifndef WEB_CARD
#ifdef FM1_NCOL
static uint32_t edp_led(const uint8_t *l, uint32_t id)     /* an LED's line (FM1_KEYMAP) */
{
    uint32_t c, r;
    for (c = 0; c < FM1_NCOL; c++)
        for (r = 1; r < 5u; r++)
            if (FM1_KEYMAP[r][c] == (int8_t)id)
                return (l[c] >> r) & 1u;
    return 0;
}
static void edp_ledm(const uint8_t *l, uint32_t *btn, uint32_t *keys)
{
    uint32_t b, k;
    *btn = *keys = 0;
    for (b = 0; b < NB; b++)
        *btn |= edp_led(l, panel.btn[b]) << b;
    for (k = 0; k < 27u; k++)
        *keys |= edp_led(l, 14u + k) << k;
}
#endif
static void edp_txt(const char *s, uint32_t n)
{
    uint32_t i, z = 0;
    for (i = 0; i < n; i++) {
        uint32_t ch = z ? 0u : (uint8_t)s[i];
        if (!ch) z = 1;
        ed_b(ch & 0x7Fu);
    }
}
static void edp_face(void)
{
    uint32_t lb, lk, db, dk, i, h;
    char pn[16];
    const track_t *t = TSEL;
    if (!edp.face || fm1_ms - edp.face_ms < EDP_FACE_MS || !ed_room())
        return;
    edp.face_ms = fm1_ms;
#ifdef FM1_NCOL
    edp_ledm(fm1_led, &lb, &lk);
    edp_ledm(fm1_led_dim, &db, &dk);
#ifdef LED_PLAY_GREEN
    lb |= (uint32_t)((fm1_led[LED_PLAY_GREEN >> 3] >> (LED_PLAY_GREEN & 7u)) & 1u) << 14;
#endif
#else
    lb = lk = db = dk = 0;                                  /* (the host tests: no LEDs) */
#endif
#ifdef PCARD_ON
    sound_name(t, pn);                                      /* (ui_draw.c) */
#else
    pn[0] = 0;
#endif
    ed_begin(ED_PANEL);
    ed_b(7);
    ed_b(lb); ed_b(lb >> 7); ed_b(lb >> 14);
    ed_b(lk); ed_b(lk >> 7); ed_b(lk >> 14); ed_b(lk >> 21);
    ed_b(db); ed_b(db >> 7);
    ed_b(dk); ed_b(dk >> 7); ed_b(dk >> 14); ed_b(dk >> 21);
    ed_b(song.sel); ed_b(t->eng_req % NENGINES); ed_b(track_cat(t) % CAT_N);
    ed_b(user_of(t) < UP_SLOTS ? user_of(t) + 1u : 0u); ed_b(song.playing != 0);
    edp_txt(pn, 16);
    edp_txt(ENGINES[t->eng_req % NENGINES]->name, 8);
#ifdef PCARD_ON
    for (i = 0; i < 4u; i++) {
        uint32_t r = pcard[i].r < 0 ? 0u : (uint32_t)pcard[i].r + 1u;
        edp_txt(pcard[i].l, 10); edp_txt(pcard[i].v, 10); edp_txt(pcard[i].u, 6);
        ed_b(r); ed_b(r >> 7); ed_b(pcard[i].dim);
    }
#else
    for (i = 0; i < 4u * 29u; i++)                          /* (no cards in this build) */
        ed_b(0);
#endif
    h = edp_hash();
    if (h == edp.face_h) {
        ed_n = 0;
        return;
    }
    edp.face_h = h;
    ed_send();
}
#else
static void edp_face(void) {}
#endif
static int ed_panel_handle(uint32_t cmd, const uint8_t *a, uint32_t na)
{
    uint32_t i;
    if (cmd != ED_PANEL)
        return 0;
    if (na >= 2u && a[0] == 5u) {                           /* (the Virtual FM-1: a section of the FM-1's state) */
        edp_take(a[1], a + 2, na - 2u);
        ed_n = 0;
        return -1;
    }
    if (na >= 1u && a[0] == 6u) {                           /* (the page: send the whole state again) */
        edp.sent = 0;
        ed_n = 0;
        return -1;
    }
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
    if (!edp.on || !edp.st)
        edp.sent = 0;                                       /* (a new link: the whole state) */
    edp.st = na >= 2u && (a[1] & 1u);
    if (na >= 2u && (a[1] & 2u) && !edp.face)
        edp.face_h = 0;                                     /* (a new plugin: the face at once) */
    edp.face = na >= 2u && (a[1] & 2u) ? 1u : 0u;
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
    edp_state();
    edp_face();
}
