/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: PANEL (cmd 84, firmware/src/editor_panel.c), the FM-1 as the Virtual FM-1's controller, against the real
 * editor handler (tests/sound_editor_test.c's harness): on / off, the reply, pushes on a button, a key, a knob; the
 * page's own panel (op 3) not sent back; the stream stops without the page's keep-alive */
#define SOUND_BRIDGE 1
#define SOUND_BRIDGE_NAME "panel remote"
#include "sound_editor_test.c"
#define P_OP 5
static uint32_t pnl(const uint8_t *a, uint32_t n) { return request(ED_PANEL, a, n); }
static uint32_t p_btn(void) { return host_wire[6] | (uint32_t)host_wire[7] << 7; }
static uint32_t p_keys(void)
{
    return host_wire[8] | (uint32_t)host_wire[9] << 7 | (uint32_t)host_wire[10] << 14 | (uint32_t)host_wire[11] << 21;
}
static uint32_t sec_seen_after_face(void)            /* (op 5 in what just came out) */
{
    for (uint32_t j = 0; j + 6u < host_wire_n; j++)
        if (host_wire[j] == 0xF0 && host_wire[j + 4] == ED_PANEL && host_wire[j + 5] == 5u) return 1;
    return 0;
}
static void service(void) { host_wire_n = 0; ed_service(); host_drain(); }

/* the state sections (op 5) in what came out: kept per section */
static uint8_t sec_buf[EDP_NSEC][700];
static uint32_t sec_len[EDP_NSEC], sec_seen;
static void take_frames(void)
{
    uint32_t i = 0;
    while (i + 7u < host_wire_n) {
        uint32_t j = i;
        while (j < host_wire_n && host_wire[j] != 0xF7) j++;
        if (j >= host_wire_n) break;
        if (host_wire[i] == 0xF0 && host_wire[i + 4] == ED_PANEL && host_wire[i + 5] == 5u && host_wire[i + 6] < EDP_NSEC) {
            uint32_t sec = host_wire[i + 6];
            sec_len[sec] = j - i - 7u;
            memcpy(sec_buf[sec], host_wire + i + 7, sec_len[sec]);
            sec_seen |= 1u << sec;
        }
        i = j + 1u;
    }
}
static void state_run(uint32_t ticks)
{
    while (ticks--) { fm1_ms += EDP_EVERY_MS; host_wire_n = 0; ed_service(); host_drain(); take_frames(); }
}
static void feed(uint32_t sec)
{
    uint8_t a[720];
    a[0] = 5; a[1] = (uint8_t)sec;
    memcpy(a + 2, sec_buf[sec], sec_len[sec]);
    pnl(a, sec_len[sec] + 2u);
}
int main(void)
{
    int bad = 0, ok;
    uint8_t a[16] = {1};
    uint32_t n;
    reset();
    panel_init();                                        /* (the default panel: labels to matrix ids) */
    fm1_in.buttons = fm1_in.notes = 0;

    n = pnl(a, 1);
    ok = n == 20u && host_wire[P_OP] == 1u && p_btn() == 0u && p_keys() == 0u && host_wire[12] == 64u && panel_remote_on;
    service();
    ok &= host_wire_n == 0u;                             /* nothing changed: no push */
    bad += check("PANEL on: the reply (op 1, 20 bytes), nothing pushed while nothing moves", ok);

    fm1_in.buttons = 1u << panel.btn[B_PLAY];
    fm1_in.notes = 1u << 3 | 1u << 26;
    service();
    ok = host_wire_n == 20u && host_wire[P_OP] == 2u && p_btn() == 1u << B_PLAY && p_keys() == (1u << 3 | 1u << 26);
    service();
    ok &= host_wire_n == 0u;
    bad += check("PANEL push: PLAY held (by label), keys F3+3 and G5, once", ok);

    panel_remote[EN_PRESET] = 2; panel_remote[EN_K4] = -1;
    service();
    ok = host_wire_n == 20u && host_wire[12 + EN_PRESET] == 66u && host_wire[12 + EN_K4] == 63u && host_wire[12] == 64u &&
         !panel_remote[EN_PRESET] && !panel_remote[EN_K4];
    bad += check("PANEL push: PRESETS +2, KNOB 4 -1 (+64), then cleared", ok);

    fm1_in.buttons = 0; fm1_in.notes = 0;
    service();
    memset(a, 0, sizeof a);
    a[0] = 3; a[1] = (uint8_t)((1u << B_SEQ) & 127u); a[2] = (uint8_t)((1u << B_SEQ) >> 7); a[3] = 1u << 5;   /* the page: SEQ held, key 5 */
    for (n = 0; n < NE; n++) a[7 + n] = 64;
    a[7 + EN_ALGO] = 65;
    pnl(a, 14);
    ok = host_wire_n == 0u && fm1_inject_btn == 1u << panel.btn[B_SEQ] && fm1_inject_notes == 1u << 5 && panel_echo[EN_ALGO] == 1;
    fm1_in.buttons = 1u << panel.btn[B_SEQ]; fm1_in.notes = 1u << 5;   /* (the matrix scan took them) */
    service();
    ok &= host_wire_n == 0u;
    bad += check("PANEL op 3: the page's SEQ and key pressed on the FM-1, ALGORITHM +1, none of it sent back", ok);

    service();
    fm1_ms += PANEL_KEEP_MS + 1u;
    service();
    ok = !edp.on && !panel_remote_on && !fm1_inject_btn && !fm1_inject_notes && !panel_echo[EN_ALGO];
    bad += check("PANEL: no keep-alive for 3 s: off, the page's buttons and keys let go", ok);

    a[0] = 1; pnl(a, 1);
    a[0] = 0; n = pnl(a, 1);
    ok = n == 7u && host_wire[P_OP] == 0u && !edp.on && !panel_remote_on;
    a[0] = 3; pnl(a, 14);
    ok &= !fm1_inject_btn;                               /* (off: the page's panel ignored) */
    bad += check("PANEL off: the reply op 0; op 3 ignored while off", ok);


    /* the state: the FM-1 the master, the Virtual FM-1 (the same firmware) follows */
    a[0] = 1; a[1] = 1; pnl(a, 2);
    take_frames();
    state_run(10);
    ok = sec_seen == (1u << EDP_NSEC) - 1u && edp.st;
    sec_seen = 0;
    state_run(10);
    ok &= sec_seen == 0u;
    bad += check("PANEL state: all 10 sections sent when the link starts, then nothing while nothing changes", ok);

    trk[1].p[P_E0] = (int16_t)(trk[1].p[P_E0] + 1);
    state_run(5);
    ok = sec_seen == 1u << 2;
    sec_seen = 0;
    ui.home = 0; ui.page = 3;
    state_run(5);
    ok &= sec_seen == 1u;
    sec_seen = 0;
    a[0] = 6; pnl(a, 1);
    state_run(10);
    ok &= sec_seen == (1u << EDP_NSEC) - 1u;
    bad += check("PANEL state: a knob of track 2 -> its section only; a page -> the screen's; 84 06 -> all again", ok);

    {   /* the FM-1 as it is now (sections kept), then the follower somewhere else; the sections put it back */
        int16_t p1[P_COUNT], g0[G_COUNT];
        uint8_t gst[GEST_BYTES], pre0, eng2, page = ui.page, fam[FAM_COUNT];
        apply_preset_to(&trk[0], 2);
        mpe_gest[0][3] = 77; mpe_gest_glob[5] = 33; song.g[0] = (int16_t)(song.g[0] + 1);
        ui.home = 0; ui.page = 4; ui.fam_last[1] = 4;
        sec_seen = 0;
        state_run(12);
        pre0 = trk[0].preset; eng2 = trk[2].eng_req;
        memcpy(p1, trk[0].p, sizeof p1); memcpy(gst, mpe_gest[0], GEST_BYTES); memcpy(g0, song.g, sizeof g0);
        memcpy(fam, ui.fam_last, sizeof fam); page = ui.page;
        ok = sec_seen != 0u;
        /* the follower: other sound, other page, other curves */
        set_engine_of(&trk[2], (eng2 + 1u) % NENGINES);
        apply_preset_to(&trk[0], 0);
        memset(mpe_gest[0], 0, GEST_BYTES); mpe_gest_glob[5] = 0; song.g[0] = (int16_t)(song.g[0] - 1);
        ui.home = 1; ui.page = 0; memset(ui.fam_last, 0, sizeof ui.fam_last);
        for (n = 0; n < EDP_NSEC; n++) feed(n);
        ok &= trk[0].preset == pre0 && !memcmp(trk[0].p, p1, sizeof p1) && !memcmp(mpe_gest[0], gst, GEST_BYTES) &&
              trk[2].eng_req == eng2 && mpe_gest_glob[5] == 33 && !memcmp(song.g, g0, sizeof g0) &&
              !ui.home && ui.page == page && !memcmp(ui.fam_last, fam, sizeof fam);
        bad += check("PANEL state taken: preset, the sound's values, curves (track + GLOBAL), globals, engine, page, page memory", ok);
    }
    {   /* the Stream Deck plugin (84 01 02): the face, op 7, once, and again only when it changes */
        uint32_t faces = 0, i, len = 0, sel;
        uint8_t b[3] = {1, 2};
        pnl(b, 2);
        for (i = 0; i < 6u; i++) {
            fm1_ms += 60u; host_wire_n = 0; ed_service(); host_drain();
            for (uint32_t j = 0; j + 6u < host_wire_n; j++)
                if (host_wire[j] == 0xF0 && host_wire[j + 4] == ED_PANEL && host_wire[j + 5] == 7u) {
                    uint32_t k = j;
                    while (k < host_wire_n && host_wire[k] != 0xF7) k++;
                    len = k - j - 6u;
                    faces++;
                }
        }
        ok = faces == 1u && len == 13u + 5u + 16u + 8u + 4u * 29u && !sec_seen_after_face();
        sel = song.sel; song.sel = (sel + 1u) % NTRK;
        fm1_ms += 60u; host_wire_n = 0; ed_service(); host_drain();
        ok &= host_wire_n > 0u;
        song.sel = (uint8_t)sel;
        bad += check("PANEL face (op 7) for the Stream Deck plugin: sent once, again when it changes; no state sections", ok);
    }
    printf("%s\n", bad ? "PANEL TEST FAILED" : "panel remote tests passed");
    return bad != 0;
}
