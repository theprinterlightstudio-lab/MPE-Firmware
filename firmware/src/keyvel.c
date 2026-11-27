/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork (ARBI MPE 1): velocity from the FM-1's own rubber keys. GLO > KEYS (ui_draw.c / ui_input.c GR_KEYS):
 *   KNOB 1 VELOCITY  OFF (every key plays SELECT VEL, kb_vel, as ever) / ON
 *   KNOB 2 CURVE     -5..+5 (the touch curve's exponent x 2 at +5, / 2 at -5: softer to harder)
 *   KNOB 3 FIXED     kb_vel, what OFF plays (and a key the sensing missed)
 * ON: hal/fm1_input.h reads the two analog key rows (PA7, PA8: 20 of the 27 keys) through the converter, a held key's
 * row driven, and the top row (PA6, 7 keys) through PA10 (the probe, fm1-velocity's experiment); keysense.c
 * (erik37's sense.c) turns the readings into each key's velocity as it lands (~5 ms after the touch). The scan's
 * on/off stays the digital one (fm1_in.notes): a key's note waits for its velocity at most KV_WAIT_MS (seq.c
 * keyboard_block, kv_key_vel), then plays at FIXED. The MASTER pot and the battery are read in the scan's slots
 * (fm1_an.master, fm1_an.batt) while it runs: the main loop must not use the converter then (master.c, main.c).
 * Settings: mpe_more[3] VELOCITY, [4] CURVE + 5 (settings_persist.c). Included by felucca.c before seq.c */
#include "keysense.c"
#define KV_ON_TARGET 1                                 /* (the host tests have no analog keys: seq.c, master.c, main.c) */
#define KV_WAIT_MS 12u
static volatile uint8_t kv_live;                       /* the analog scan runs (kv_apply) */
static uint8_t kv_vel[SN_NKEYS];                       /* a landed key's velocity, until its note takes it */
static uint32_t kv_t[SN_NKEYS];                        /* a press seen by the digital scan: when (ms | 1), 0 none */

static __attribute__((noinline)) void kv_sample(uint32_t key, uint32_t v, int driven)
{
    if (kv_live && key < SN_NKEYS)
        sense_sample(key, v, fm1_ticks(), driven);
}
static __attribute__((noinline)) int kv_drive(uint32_t key) { return kv_live && sense_want_drive(key); }
static __attribute__((noinline)) void kv_probe(uint32_t key, uint32_t v, uint32_t pressed)
{
    if (kv_live && key < SN_NKEYS)
        sense_probe(key, v, pressed);
}
static __attribute__((noinline)) int kv_led_ok(uint32_t key) { return !kv_live || key >= SN_NKEYS || sn_key[key].st == SN_OPEN; }

/* the analog keys: those on rows PA7 / PA8 (bit k: key k) */
static uint32_t kv_analog_mask(void)
{
    uint32_t m = 0, c, r;
    for (c = 0; c < FM1_NCOL; c++)
        for (r = 3; r <= 4u; r++)
            if (FM1_KEYMAP[r][c] >= 14)
                m |= 1u << (FM1_KEYMAP[r][c] - 14);
    return m;
}
/* CTL-1's settings (erik37 lib/touch.c touch_config), the curve's exponent 70 x 2^(CURVE / 5) */
static void kv_config(void)
{
    static const uint16_t CURVE[11] = {35, 40, 46, 53, 61, 70, 80, 92, 106, 122, 140};
    sn_cfg.touch = 900;
    sn_cfg.press = 400;
    sn_cfg.release = 600;
    sn_cfg.wait = 2;
    sn_cfg.v_lo = 0;
    sn_cfg.v_hi = 72;
    sn_cfg.vmax = 127;
    sn_cfg.at_range = 32;
    sn_cfg.drive = 2;
    sn_cfg.d_curve = CURVE[clamp(kv_curve, -5, 5) + 5];
    sn_cfg.d_ceil = 896;
    sn_cfg.d_floor = 530;
    sn_cfg.d_at_range = 64;
    sn_cfg.t_lo = 0;
    sn_cfg.t_hi = 43;
    sn_cfg.t_curve = 240;
    sn_cfg.learn = 0;
    sn_cfg.ticks_per_ms = 24000;
}
/* the setting into the scan: ON starts the analog rows (and the pot / battery slots), OFF gives the converter back */
static void kv_apply(void)
{
    if (kv_on && !kv_live) {
        sense_init(kv_analog_mask());
        kv_config();
        memset(kv_vel, 0, sizeof kv_vel);
        memset(kv_t, 0, sizeof kv_t);
        {
            int32_t a = fm1_adc_read(FM1_ADC_MASTER), b = fm1_adc_read(FM1_ADC_BATT);   /* (the slots come round in a
                                                                                        * frame: no dip meanwhile) */
            if (a >= 0)
                fm1_an.master = (uint16_t)a;
            if (b >= 0)
                fm1_an.batt = (uint16_t)b;
        }
        fm1_an.drive = 1;
        fm1_an.probe = 1;
        kv_live = 1;
        fm1_an.con = (uint16_t)FM1_ADC_CON(7, 2);
    } else if (!kv_on && kv_live) {
        fm1_an.con = 0;
        kv_live = 0;
    } else if (kv_live)
        kv_config();                                   /* (the CURVE) */
}
/* the converter's readings while the scan has it (master.c, main.c); -1: read it yourself */
static int32_t kv_pot(void) { return kv_live ? (int32_t)fm1_an.master : -1; }
static int32_t kv_batt(void) { return kv_live ? (int32_t)fm1_an.batt : -1; }

/* seq.c keyboard_block, key k just pressed (the digital scan): its velocity; 0 = not yet (try again next block) */
static __attribute__((noinline)) uint32_t kv_key_vel(uint32_t k, uint32_t fixed)
{
    sense_ev_t e;
    while (sense_take(&e))                             /* the landings since: each key's velocity */
        if (e.type == EV_ON && e.key < SN_NKEYS)
            kv_vel[e.key] = e.vel ? e.vel : 1u;
    if (!kv_live || k >= SN_NKEYS)
        return fixed;
    if (!kv_t[k])
        kv_t[k] = fm1_ms | 1u;
    if (kv_vel[k] || (!sense_is_analog(k) && k >= SN_TOP0 && sense_probe_velocity(k))) {
        uint32_t v = kv_vel[k] ? kv_vel[k] : sense_probe_velocity(k);
        if (!sense_is_analog(k) && fm1_ms - kv_t[k] < 5u)
            return 0;                                  /* (the top row: its peak a few ms in) */
        kv_vel[k] = 0;
        kv_t[k] = 0;
        return v;
    }
    if (fm1_ms - kv_t[k] < KV_WAIT_MS)
        return 0;
    kv_t[k] = 0;
    return fixed;                                      /* (missed: as OFF) */
}
static __attribute__((noinline)) void kv_key_up(uint32_t k)
{
    if (k < SN_NKEYS) {
        kv_vel[k] = 0;
        kv_t[k] = 0;
    }
}
