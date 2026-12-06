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
static void service(void) { host_wire_n = 0; ed_service(); host_drain(); }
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

    printf("%s\n", bad ? "PANEL TEST FAILED" : "panel remote tests passed");
    return bad != 0;
}
