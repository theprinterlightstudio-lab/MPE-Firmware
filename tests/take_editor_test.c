/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the piano roll's take over the editor (cmd 83, firmware/src/editor_take.c) against the real editor
 * handler, roll.c and roll_store.c on a RAM NOR flash (tests/sound_editor_test.c's harness): the head, notes put, read
 * back a page at a time, replaced, deleted; LENGTH QUANT MODE; bad notes refused, a full take; SAVE, CLEAR, REVERT */
#define SOUND_BRIDGE 1
#define SOUND_BRIDGE_NAME "take editor"
#include "sound_editor_test.c"
static uint32_t take(const uint8_t *a, uint32_t n) { return request(ED_TAKE, a, n); }
#define T_OP 5
#define T_RC 6
#define T_BARS 7
#define T_N 8
#define T_FLAGS 14
#define T_NOTES 23                                   /* GET: from (2), count, then the notes */
static uint32_t t_n(void) { return host_wire[T_N] | (uint32_t)host_wire[T_N + 1] << 7; }
static void note_bytes(uint8_t *b, uint32_t start, uint32_t len, uint32_t note, uint32_t press)
{
    uint32_t k;
    memset(b, 0, ED_TAKE_NOTE);
    b[0] = (uint8_t)(start & 127u); b[1] = (uint8_t)(start >> 7);
    b[2] = (uint8_t)(len & 127u); b[3] = (uint8_t)(len >> 7);
    b[4] = (uint8_t)note; b[5] = 100; b[6] = 40;
    for (k = 0; k < ROLL_PTS; k++) {
        uint32_t u = (uint32_t)(8192 + (int32_t)k * 100);
        b[8 + 2 * k] = (uint8_t)(u & 127u); b[9 + 2 * k] = (uint8_t)(u >> 7);
        b[40 + k] = (uint8_t)press;
        b[56 + k] = (uint8_t)(k * 8u);
    }
}
static uint32_t put(uint32_t idx, uint32_t start, uint32_t len, uint32_t note)
{
    uint8_t a[3 + ED_TAKE_NOTE] = {3, (uint8_t)(idx & 127u), (uint8_t)(idx >> 7)};
    note_bytes(a + 3, start, len, note, 90);
    take(a, sizeof a);
    return host_wire[T_RC];
}
int main(void)
{
    int bad = 0, ok;
    uint32_t i, n;
    uint8_t a[8];
    memset(nor, 0xFF, sizeof nor);
    reset();
    song.g[G_ROUTE] = ROUTE_MPE;
    roll_boot();

    a[0] = 0;
    n = take(a, 1);
    ok = n > 20u && host_wire[T_OP] == 0 && host_wire[T_RC] == 0 && host_wire[T_BARS] == 8u && t_n() == 0u &&
         (host_wire[T_FLAGS] & 32u) && !(host_wire[T_FLAGS] & 1u);
    bad += check("TAKE head: 8 bars, no notes, MPE mode, nothing saved", ok);

    for (i = 0; i < 20u; i++)
        ok &= put(i, i * 16u, 12u, 50u + i) == 0u;
    ok &= t_n() == 20u && roll.h.n == 20u && roll.note[3].note == 53u && roll.note[3].start == 48u &&
          roll.note[3].bend[2] == 200 && roll.note[3].press[5] == 90u && roll.note[3].slide[2] == 16u && roll_rs.dirty;
    a[0] = 1; a[1] = 16; a[2] = 0; a[3] = 8;           /* GET from 16: the last 4 */
    take(a, 4);
    ok &= host_wire[T_OP] == 1 && host_wire[T_NOTES - 1] == 4u && host_wire[T_NOTES + 4] == 66u &&
          host_wire[T_NOTES + 72u * 3u + 4] == 69u && host_wire[T_NOTES + 40] == 90u;
    bad += check("PUT adds notes (their 16 points as sent); GET reads them back a page at a time", ok);

    ok = put(3, 8, 20, 72) == 0u && roll.h.n == 20u && roll.note[3].note == 72u && roll.note[3].len == 20u;
    ok &= put(30, 0, 8, 60) == 1u && roll.h.n == 20u;           /* (past the end) */
    ok &= put(20, 2000, 8, 60) == 1u && roll.h.n == 20u;       /* (starts past the LENGTH) */
    ok &= put(20, 0, 0, 60) == 1u;                              /* (no length) */
    a[0] = 4; a[1] = 0; a[2] = 0;
    take(a, 3);
    ok &= host_wire[T_RC] == 0u && roll.h.n == 19u && roll.note[0].note == 69u;   /* (the last took its place) */
    bad += check("PUT replaces a note; bad notes refused (rc 1); DELETE (the last note takes its place)", ok);

    a[0] = 2; a[1] = 4; a[2] = RQ_16; a[3] = RL_REPLACE;
    take(a, 4);
    ok = roll.h.steps == 64u && roll.h.quant == RQ_16 && roll.h.mode == RL_REPLACE && host_wire[T_BARS] == 4u;
    a[1] = 99; a[2] = 9; a[3] = 9;
    take(a, 4);
    ok &= roll.h.steps == 512u && roll.h.quant == RQ_16 && roll.h.mode == RL_REPLACE;
    bad += check("LENGTH QUANT MODE set (bars clamped 1..32, a bad QUANT / MODE kept)", ok);

    transport_req = 0;                                 /* PLAY / STOP: the transport request, as the PLAY button's */
    a[0] = 8; a[1] = 1;
    take(a, 2);
    ok = host_wire[T_RC] == 0u && transport_req == 1u;
    a[1] = 0;
    take(a, 2);
    ok &= host_wire[T_RC] == 0u && transport_req == 2u;
    transport_req = 0;
    bad += check("PLAY / STOP (op 8): the transport asked to start, then to stop", ok);

    a[0] = 6;
    take(a, 1);
    ok = host_wire[T_RC] == 0u && (host_wire[T_FLAGS] & 1u) && !(host_wire[T_FLAGS] & 2u);   /* (the RAM copy here; flash: persistence_test) */
    a[0] = 5;
    take(a, 1);
    ok &= roll.h.n == 0u && (host_wire[T_FLAGS] & 2u);
    a[0] = 7;
    take(a, 1);
    ok &= host_wire[T_RC] == 0u && roll.h.n == 19u && roll.h.steps == 512u && roll.note[0].note == 69u && !roll_rs.dirty;
    song.playing = 1;                                  /* (SAVE stops the transport first) */
    a[0] = 6;
    take(a, 1);
    ok &= host_wire[T_RC] == 0u || host_wire[T_RC] == 2u;
    song.playing = 0;
    bad += check("SAVE keeps the take; CLEAR; REVERT brings the saved take back", ok);

    for (i = roll.h.n; i < ROLL_MAX; i++)
        (void)put(i, 0, 8, 60);
    ok = roll.h.n == ROLL_MAX && put(ROLL_MAX, 0, 8, 60) == 5u;
    bad += check("a full take: PUT refused (rc 5)", ok);
    printf("%s\n", bad ? "TAKE EDITOR TEST FAILED" : "take editor tests passed");
    return bad != 0;
}
