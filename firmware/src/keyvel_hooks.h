/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork (ARBI MPE 1): the FM-1's own keys with velocity. hal/fm1_input.h's analog key rows (erik37 / fm1-velocity:
 * Charles Vestal, MPL-2.0) report each key's reading through these hooks, to keyvel.c (keysense.c's sensing). Included
 * by felucca.c before fm1_input.h; keyvel.c is included later (before seq.c, which plays the keys) */
#pragma once
#include <stdint.h>
static void kv_sample(uint32_t key, uint32_t v, int driven);
static int kv_drive(uint32_t key);
static void kv_probe(uint32_t key, uint32_t v, uint32_t pressed);
static int kv_led_ok(uint32_t key);
#define FM1_KEY_OF(col, rowbit) ((uint32_t)FM1_KEYMAP[rowbit][col] - 14u)
#define FM1_INPUT_ANALOG(col, rowbit, v, driven) \
    (FM1_KEYMAP[rowbit][col] >= 14 ? kv_sample(FM1_KEY_OF(col, rowbit), (v), (int)(driven)) : (void)0)
#define FM1_INPUT_DRIVE(col, rowbit) (FM1_KEYMAP[rowbit][col] >= 14 && kv_drive(FM1_KEY_OF(col, rowbit)))
#define FM1_INPUT_PROBE(col, rowbit, v, pressed) \
    (FM1_KEYMAP[rowbit][col] >= 14 ? kv_probe(FM1_KEY_OF(col, rowbit), (v), (pressed)) : (void)0)
#define FM1_INPUT_LED_OK(col, rowbit) (FM1_KEYMAP[rowbit][col] < 14 || kv_led_ok(FM1_KEY_OF(col, rowbit)))
