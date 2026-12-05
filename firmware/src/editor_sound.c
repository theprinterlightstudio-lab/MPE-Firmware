/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the sound editor's command (web/sound.html; EDITOR_PROTOCOL.md "ARBI: SOUND (82)") and SAVE in place
 * for factory sounds. Included by editor.c.
 *
 * The sound store (OBJ_SNDOV, storage.c; flash 0xD0000 / 0xD1000, below the recorded gestures at the top of user sample
 * slot 3, which is 32 KiB since): a factory sound saved in place keeps its parameters here, keyed by (engine, preset).
 * Loading that factory sound again (the browser, a Program Change, the editor) takes them (ui.c apply_preset_to ->
 * snd_ov_hook). The factory table in the firmware is never changed; FORGET (op 6) drops the entry: the factory sound
 * again. A user preset's sound saved in place is written into its own slot (up_store_cat), never another one.
 *   payload: "SOV1", P_COUNT, 0, 0, 0, then SOV_N entries of SOV_E bytes:
 *     [0] 1 used, [1] the engine, [2] the factory preset, [3] 0, [4 + i] parameter i + 64 (the track's own, param_kept: 64)
 *   A payload of another P_COUNT is ignored (a later firmware that adds parameters starts the store again).
 * Only the main loop touches it (st_buf). Without flash nothing is kept (rc 2). */
enum { ED_SOUND = 82 };
#define SOV_N 32u
#define SOV_E 116u
#define SOV_HDR 8u
#define SOV_LEN (SOV_HDR + SOV_N * SOV_E)
_Static_assert(SOV_LEN <= ST_PAYLOAD_MAX, "the sound store fits one flash object");
_Static_assert(4u + P_COUNT <= SOV_E, "a sound store entry holds every parameter");
static uint8_t sov_idx[SOV_N][2];                    /* engine + 1 (0: empty), preset */
static uint8_t sov_copy = 0xFFu;                     /* the current copy (0 A, 1 B), 0xFF: none */

static int sov_hdr_ok(const uint8_t *b)
{
    return b[0] == 'S' && b[1] == 'O' && b[2] == 'V' && b[3] == '1' && b[4] == P_COUNT;
}
static int32_t sov_find(uint32_t eng, uint32_t pre)
{
    uint32_t i;
    for (i = 0; i < SOV_N; i++)
        if (sov_idx[i][0] == eng + 1u && sov_idx[i][1] == pre)
            return (int32_t)i;
    return -1;
}
/* ui.c apply_preset_to (snd_ov_hook): a factory sound saved in place gets its saved parameters */
static void sov_apply(track_t *t)
{
    uint8_t e[SOV_E];
    uint32_t i, eng = t->eng_req % NENGINES;
    int32_t k;
    if (t->user || sov_copy > 1u || (k = sov_find(eng, t->preset)) < 0)
        return;
    if (st_read(st_sector(OBJ_SNDOV, sov_copy) + ST_PAYLOAD_OFF + SOV_HDR + (uint32_t)k * SOV_E, e, SOV_E) ||
        e[0] != 1u || e[1] != eng || e[2] != t->preset)
        return;
    for (i = 0; i < P_COUNT; i++)
        if (!param_kept(i))
            t->p[i] = (int16_t)param_fit(param_desc_of(eng, i), (int32_t)e[4u + i] - 64);
}
/* power-on (main.c, after persist_boot) and after each write: the index of what the store holds */
static void snd_store_boot(void)
{
    st_hdr_t h;
    int c;
    uint32_t i;
    memset(sov_idx, 0, sizeof sov_idx);
    sov_copy = 0xFFu;
    snd_ov_hook = sov_apply;
    if (!flash_ok)
        return;
    c = st_current(OBJ_SNDOV, &h);
    if (c < 0 || h.len != SOV_LEN || !sov_hdr_ok(st_buf))
        return;
    sov_copy = (uint8_t)c;
    for (i = 0; i < SOV_N; i++) {
        const uint8_t *e = st_buf + SOV_HDR + i * SOV_E;
        if (e[0] == 1u && e[1] < NENGINES) {
            sov_idx[i][0] = (uint8_t)(e[1] + 1u);
            sov_idx[i][1] = e[2];
        }
    }
}
/* the factory sound track t plays -> the store (del: its entry dropped). 0 ok, 2 flash, 5 full (SOV_N sounds) */
static uint32_t sov_write(const track_t *t, uint32_t del)
{
    st_hdr_t h;
    int c;
    uint32_t i, eng = t->eng_req % NENGINES, pre = t->preset;
    int32_t k = -1;
    uint8_t *e;
    if (!flash_ok)
        return 2u;
    c = st_current(OBJ_SNDOV, &h);
    if (c < 0 || h.len != SOV_LEN || !sov_hdr_ok(st_buf)) {
        memset(st_buf, 0, SOV_LEN);
        st_buf[0] = 'S', st_buf[1] = 'O', st_buf[2] = 'V', st_buf[3] = '1', st_buf[4] = P_COUNT;
    }
    for (i = 0; i < SOV_N && k < 0; i++) {
        e = st_buf + SOV_HDR + i * SOV_E;
        if (e[0] == 1u && e[1] == eng && e[2] == pre)
            k = (int32_t)i;
    }
    if (k < 0 && del)
        return 0u;                                   /* (nothing kept for it: nothing to forget) */
    for (i = 0; i < SOV_N && k < 0; i++)
        if (st_buf[SOV_HDR + i * SOV_E] != 1u)
            k = (int32_t)i;
    if (k < 0)
        return 5u;
    e = st_buf + SOV_HDR + (uint32_t)k * SOV_E;
    memset(e, 0, SOV_E);
    if (!del) {
        e[0] = 1u, e[1] = (uint8_t)eng, e[2] = (uint8_t)pre;
        for (i = 0; i < P_COUNT; i++)
            e[4u + i] = (uint8_t)(param_kept(i) ? 64 : clamp(motion_base_value(t, i), -64, 191) + 64);
    }
    if (st_write(OBJ_SNDOV, SOV_LEN, c == 0 ? 1u : 0u, c < 0 ? 0u : h.seq))
        return 2u;
    snd_store_boot();
    return 0u;
}

/* the gesture curves, routes and ARP / SCL / CHORD of the selected sound kept for it in place (core.h gest_tab), as
 * the device's SAVE on a gesture page (ui_gest.c gest_save); 0 ok, 5 full */
static uint32_t ed_gest_keep(void)
{
    track_t *t = TSEL;
    uint32_t tr = song.sel % NTRK, i;
    int32_t k = gest_tab_find(t->eng_req, t->preset, t->user);
    uint8_t *e;
    for (i = 0; k < 0 && i < GEST_TAB_N; i++)
        if (gest_tab[i * GEST_TAB_E] != 1u)
            k = (int32_t)i;
    if (k < 0)
        return 5u;
    e = &gest_tab[(uint32_t)k * GEST_TAB_E];
    memset(e, 0, GEST_TAB_E);
    e[0] = 1u;
    e[1] = t->eng_req;
    e[2] = t->user ? 0u : t->preset;
    e[3] = t->user;
    memcpy(e + 4, mpe_gest[tr], GEST_BYTES);
    for (i = 0; i < GEST_N; i++) {
        gest_rt[((uint32_t)k * GEST_N + i) * 2u] = mpe_rt[tr][i];
        gest_rt[((uint32_t)k * GEST_N + i) * 2u + 1u] = (uint8_t)(mpe_ra[tr][i] + 128);
    }
    e[GEST_TAB_KEPT] = 1u;
    for (i = 0; i < sizeof SND_KEEP; i++)
        e[GEST_TAB_KEPT + 1u + i] = (uint8_t)(clamp(motion_base_value(t, SND_KEEP[i]), -64, 127) + 64);
    return 0u;
}
/* SAVE in place: the selected sound written where it came from. 0 saved, 2 flash (or the transport would not stop),
 * 5 the store is full */
static uint32_t ed_snd_save(void)
{
    track_t *t = TSEL;
    uint32_t rc;
    if (flash_ok && ed_flash_stop())
        return 2u;
    if (t->user) {
        uint32_t k = t->user - 1u;
        char nm[13];
        int r;
        up_name(k, nm);
        r = up_store_cat(k, nm, up_cat(k));          /* (the slot it came from: its name and category kept) */
        if (r == 1 || r == 2)
            return 2u;
    } else if ((rc = sov_write(t, 0u)) != 0u)
        return rc;
    if ((rc = ed_gest_keep()) != 0u)
        return rc;
    settings_save();
    ui_message("SAVED IN PLACE");
    ui.force = 1;
    return 0u;
}
/* the selected sound loaded again as it was saved (forget: a factory sound's saved edits dropped first) */
static uint32_t ed_snd_reload(uint32_t forget)
{
    track_t *t = TSEL;
    uint32_t rc = 0;
    if (forget) {
        int32_t k;
        if (t->user)
            return 1u;                               /* (a user preset has no factory sound to go back to) */
        if (flash_ok && ed_flash_stop())
            return 2u;
        if ((rc = sov_write(t, 1u)) != 0u)
            return rc;
        if ((k = gest_tab_find(t->eng_req, t->preset, 0)) >= 0) {
            memset(&gest_tab[(uint32_t)k * GEST_TAB_E], 0, GEST_TAB_E);
            settings_save();
        }
    }
    if (t->user)
        rc = up_load(t->user - 1u) ? 1u : 0u;
    else
        apply_preset_to(t, t->preset);
    ui.force = 1;
    return rc;
}

/* a curve block (core.h mpe_gest layout) as 29 bytes: the 20 curve bytes, the flags, the 8 DEPTH fields */
static void ed_gest_out(const uint8_t *b)
{
    uint32_t i;
    for (i = 0; i < GEST_FLAGS; i++)
        ed_b(b[i]);
    ed_b(b[GEST_FLAGS] & 0x3Fu);
    for (i = 0; i < GD_N; i++)
        ed_b(gd_get(b, i));
}
static void ed_gest_in(uint8_t *b, const uint8_t *a)
{
    uint32_t i;
    for (i = 0; i < GEST_FLAGS; i++)
        b[i] = gest_byte_fit(i, a[i]);
    b[GEST_FLAGS] = (uint8_t)(a[GEST_FLAGS] & 0x3Fu);
    for (i = 0; i < GD_N; i++)
        gd_put(b, i, a[GEST_FLAGS + 1u + i]);
}
#define ED_GEST_IN (GEST_FLAGS + 1u + GD_N)          /* 29 */

static void ed_sound_reply(uint32_t op, uint32_t rc)
{
    track_t *t = TSEL;
    uint32_t tr = song.sel % NTRK, i, eng = t->eng_req % NENGINES, flags = 0;
    char nm[13];
    if (!t->user && sov_find(eng, t->preset) >= 0)
        flags |= 1u;                                 /* a factory sound with edits saved in place */
    if (gest_tab_find(t->eng_req, t->preset, t->user) >= 0)
        flags |= 2u;                                 /* gestures kept for it in place */
    ed_b(op); ed_b(rc); ed_b(tr); ed_b(eng); ed_b(t->preset); ed_b(t->user); ed_b(flags);
    ed_gest_out(mpe_gest[tr]);
    ed_gest_out(mpe_gest_glob);
    for (i = 0; i < GEST_N; i++)
        ed_b(mpe_rt[tr][i]);
    for (i = 0; i < GEST_N; i++)
        ed_v(mpe_ra[tr][i]);
    ed_b(mpe_bend); ed_b(mpe_src_slide); ed_b(mpe_src_press);
    if (t->user)
        up_name(t->user - 1u, nm);
    else {
        const engine_t *e = ENGINES[eng];
        str_cpy(nm, e->npresets ? e->presets[t->preset % e->npresets].name : "", 13);
    }
    ed_str(nm, 12);
    ed_b(SOV_N); ed_b(GEST_TAB_N);
}
/* op 7: where each gesture is now (the newest finger of the selected part; STRIKE the last note-on), as the
 * device's curve pages show it: per gesture has (0/1), the input v14 and the curve's output v14 (-8192..8191) */
static void ed_sound_live(void)
{
    uint32_t tr = song.sel % NTRK, f = glane_fing[tr], g;
    ed_b(7); ed_b(0);
    for (g = 0; g < GEST_N; g++) {
        int32_t x = 0, y = 0, has = 0;
        const midi_channel_t *c = f && f <= 16u ? &midi_ch[f - 1u] : 0;
        if (song.g[G_ROUTE] == ROUTE_MPE) {
            if (g == GEST_STRIKE) {
                x = (int32_t)gest_last_vel[tr] * 258;
                has = gest_last_vel[tr] != 0u;
            } else if (c && (c->owned[tr] || g == GEST_LIFT)) {
                x = g == GEST_GLIDE ? (int32_t)c->bend * 4 : g == GEST_SLIDE ? ((int32_t)c->cc74 - 64) * 512 :
                    g == GEST_PRESS ? (int32_t)c->at * 258 : (int32_t)c->lift * 258;
                has = g != GEST_LIFT || c->lift;
            }
        }
        x = clamp(x, -32768, 32767);
        if (has)
            y = g == GEST_GLIDE || g == GEST_SLIDE ? gest_curve_bi(tr, g, x) : gest_curve(tr, g, x < 0 ? 0 : x);
        ed_b((uint32_t)has); ed_v(x / 4); ed_v(y / 4);
    }
}
/* SOUND (82), the selected track: 0 query; 1 + 29 the sound's curve block; 2 + 5 routes + 5 x v14 amounts; 3 + 29 the
 * GLOBAL curve block; 4 SAVE in place; 5 reload as saved; 6 forget a factory sound's saved edits (and reload); 7 live;
 * 8 the factory sounds saved in place */
static int ed_sound_handle(uint32_t cmd, const uint8_t *a, uint32_t n)
{
    uint32_t tr = song.sel % NTRK, rc = 0, op, i;
    if (cmd != ED_SOUND)
        return 0;
    op = n ? a[0] : 0u;
    if (op == 7u && n == 1u) {
        ed_sound_live();
        return 1;
    }
    if (op == 8u && n == 1u) {                       /* the factory sounds the store holds: count, then (engine, preset) */
        uint32_t c = 0;
        ed_b(8); ed_b(0);
        for (i = 0; i < SOV_N; i++)
            c += sov_idx[i][0] != 0u;
        ed_b(c);
        for (i = 0; i < SOV_N; i++)
            if (sov_idx[i][0]) {
                ed_b(sov_idx[i][0] - 1u);
                ed_b(sov_idx[i][1]);
            }
        return 1;
    }
    if (op == 1u && n == 1u + ED_GEST_IN)
        ed_gest_in(mpe_gest[tr], a + 1);
    else if (op == 3u && n == 1u + ED_GEST_IN) {
        ed_gest_in(mpe_gest_glob, a + 1);
        settings_later();
    } else if (op == 2u && n == 1u + GEST_N * 3u) {
        for (i = 0; i < GEST_N; i++) {
            uint32_t r = a[1u + i];
            int32_t v = ed_rv(a + 1u + GEST_N + 2u * i);
            r = r <= GRT_MAX ? r : GRT_DEF;
            mpe_rt[tr][i] = (uint8_t)r;
            mpe_ra[tr][i] = (int8_t)(r == GRT_OFF ? 0 : r == GRT_DEF ? clamp(v, -100, 100) : clamp(v, -64, 64));
        }
    } else if (op == 4u && n == 1u)
        rc = ed_snd_save();
    else if ((op == 5u || op == 6u) && n == 1u)
        rc = ed_snd_reload(op == 6u);
    else if (!(op == 0u && n <= 1u))
        rc = 1u;
    if (op >= 1u && op <= 3u && !rc)
        ui.force = 1;
    ed_sound_reply(op, rc);
    return 1;
}
