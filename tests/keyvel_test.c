/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork, the FM-1's own keys with velocity (firmware/src/keysense.c, erik37's sense.c with its float maps in
 * integers): the integer log2 / pow against libm; a key pressed hard lands with a high velocity, a soft one low; each
 * press gives one note-on, its release one note-off; the top row's probe the same way */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
static int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
#include "../firmware/src/keysense.c"

static int bad;
static void check(const char *what, int ok)
{
    printf("keyvel: %-74s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}
static uint32_t now;
/* key k pressed: open, touching, landing at `land` (pulled-up) with its driven readings at `dland`, held, released */
static int press(uint32_t k, uint32_t land, uint32_t dland, uint8_t *vel, int *offs)
{
    sense_ev_t e;
    int ons = 0, i;
    *offs = 0;
    for (i = 0; i < 3; i++, now += 53000)                     /* (2.2 ms a sample at 24 MHz) */
        sense_sample(k, 1023, now, 0);
    sense_sample(k, 850, now, 0), now += 53000;               /* the touch */
    for (i = 0; i < 12; i++, now += 53000) {                  /* landed and held: pulled-up and driven by turns */
        if (sense_want_drive(k))
            sense_sample(k, dland, now, 1);
        else
            sense_sample(k, land, now, 0);
    }
    for (i = 0; i < 6; i++, now += 53000)                     /* released */
        sense_sample(k, 1023, now, 0);
    while (sense_take(&e)) {
        if (e.type == EV_ON && e.key == k) {
            ons++;
            *vel = e.vel;
        }
        *offs += e.type == EV_OFF && e.key == k;
    }
    return ons;
}
int main(void)
{
    uint32_t i, worst = 0;
    uint8_t hard = 0, soft = 0, mid = 0;
    int offs, ons;
    for (i = 1; i < 2000u; i += 7u) {                         /* log2 in Q16 */
        int32_t e = kv_log2_q16(i) - (int32_t)lround(log2((double)i) * 65536.0);
        worst = (uint32_t)(e < 0 ? -e : e) > worst ? (uint32_t)(e < 0 ? -e : e) : worst;
    }
    check("integer log2 within 0.0005 of libm", worst < 33u);
    worst = 0;
    for (i = 1; i <= 64u; i++) {                              /* x^c, x in (0, 1], c 0.35 .. 2.4 */
        uint32_t c;
        for (c = 35; c <= 240; c += 35) {
            double want = pow(i / 64.0, c / 100.0) * 65536.0;
            int32_t e = (int32_t)kv_pow_q16(i * 1024u, c) - (int32_t)lround(want);
            worst = (uint32_t)(e < 0 ? -e : e) > worst ? (uint32_t)(e < 0 ? -e : e) : worst;
        }
    }
    check("integer pow within 0.004 of libm", worst < 262u);

    sense_init(0x00FFFFFu);                                    /* (keys 0..19 analog) */
    sn_cfg.touch = 900, sn_cfg.press = 400, sn_cfg.release = 600, sn_cfg.wait = 2, sn_cfg.v_lo = 0, sn_cfg.v_hi = 72;
    sn_cfg.vmax = 127, sn_cfg.drive = 2, sn_cfg.d_curve = 70, sn_cfg.d_ceil = 896, sn_cfg.d_floor = 530;
    sn_cfg.ticks_per_ms = 24000;
    sense_cal_reset();
    ons = press(3, 190, 540, &hard, &offs);
    check("a hard press: one note-on, one note-off", ons == 1 && offs == 1);
    press(3, 230, 720, &mid, &offs);
    press(3, 300, 880, &soft, &offs);
    printf("keyvel:   hard %u, medium %u, soft %u\n", hard, mid, soft);
    check("velocity follows the force: hard > medium > soft", hard > mid && mid > soft && hard >= 100u && soft <= 40u);
    printf(bad ? "KEYVEL TEST FAILED\n" : "keyvel test passed\n");
    return bad != 0;
}
