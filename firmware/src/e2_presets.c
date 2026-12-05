/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the Equator2-style factory sounds' extra records (e2_presets.h E2_PACK, made by tools/eq2_to_arbi.py; the
 * audit: docs/EQUATOR2_AUDIT.md). A preset_t holds E0..E7, the amp ADSR, ENV > FILTER, MONO and the sends; these add what
 * it has no room for: the filter TYPE, the LFO, GLIDE, the INSERT, the matrix slots, the sound's own STRIKE..LIFT curves
 * and where each gesture goes (EDIT > GESTURES). Factory sounds only: a user preset (t->user) keeps its own record.
 * Included by ui.c just before gest_tab_load: apply_preset_to calls e2_extra_params after the preset_t values, and
 * gest_tab_load calls e2_extra_gest before what SAVE gave the sound in place (which wins). Packed (flash is tight):
 * e2_next unpacks one record */
#define E2_WITH_EXTRA 1
#include "e2_presets.h"

#define E2_MAXP 24u                      /* (ARBI: 22 at most since OSC 3) */
typedef struct {
    uint8_t eng, preset;                 /* ENGINES[eng]->presets[preset] */
    uint8_t np, pv[E2_MAXP][2];          /* P_* id, value (signed) */
    uint8_t gest[GEST_BYTES];            /* mpe_gest's layout (core.h); DEPTH bytes 21..23 0 */
    uint8_t rt[GEST_N];                  /* mpe_rt: GRT_DEF / GRT_OFF / GRT_DST + d */
    int8_t ra[GEST_N];                   /* mpe_ra */
} e2_extra_t;

/* unpack the record at *k of E2_PACK into x, *k past it; 0 at the end */
static int e2_next(uint32_t *k, e2_extra_t *x)
{
    const uint8_t *b = E2_PACK;
    uint32_t i, g, m;
    if (*k >= sizeof E2_PACK)
        return 0;
    memset(x, 0, sizeof *x);
    x->eng = b[*k] & 0x80u ? 14u : 0u;
    x->preset = b[(*k)++] & 0x7Fu;
    x->np = b[(*k)++];
    for (i = 0; i < x->np; i++, *k += 2u)
        if (i < E2_MAXP) {
            x->pv[i][0] = b[*k];
            x->pv[i][1] = b[*k + 1u];
        }
    if (x->np > E2_MAXP)
        x->np = E2_MAXP;
    x->gest[GEST_FLAGS] = b[(*k)++];
    for (g = 0; g < GEST_N; g++)
        if (x->gest[GEST_FLAGS] >> g & 1u)
            for (i = 0; i < 4u; i++)
                x->gest[4u * g + i] = b[(*k)++];
    m = b[(*k)++];
    for (g = 0; g < GEST_N; g++)
        if (m >> g & 1u) {
            x->rt[g] = b[(*k)++];
            x->ra[g] = (int8_t)b[(*k)++];
        }
    return 1;
}

/* the record of factory preset `preset` of engine `eng`, 0: none */
static int e2_find(uint32_t eng, uint32_t preset, e2_extra_t *x)
{
    uint32_t k = 0;
    if (eng != 0u && eng != 14u)
        return 0;
    while (e2_next(&k, x))
        if (x->eng == eng && x->preset == preset)
            return 1;
    return 0;
}

static int e2_of(const track_t *t, e2_extra_t *x)
{
    return !t->user && e2_find(t->eng_req % NENGINES, t->preset, x);
}

/* the common parameters of the record (P_* below P_E0), each fitted to its range */
static void e2_extra_params(track_t *t)
{
    e2_extra_t x;
    uint32_t i;
    if (!e2_of(t, &x))
        return;
    for (i = 0; i < x.np; i++)
        if (x.pv[i][0] < P_E0)
            t->p[x.pv[i][0]] = (int16_t)param_fit(param_desc_of(x.eng, x.pv[i][0]), (int8_t)x.pv[i][1]);
}

/* its curves and gesture routes (mpe_rt / mpe_ra were just cleared by gest_tab_load) */
static void e2_extra_gest(track_t *t)
{
    e2_extra_t x;
    uint32_t k, tr = trk_index(t);
    if (!e2_of(t, &x))
        return;
    memcpy(mpe_gest[tr], x.gest, GEST_BYTES);
    for (k = 0; k < GEST_N; k++) {
        mpe_rt[tr][k] = (uint8_t)(x.rt[k] <= GRT_MAX ? x.rt[k] : GRT_DEF);
        mpe_ra[tr][k] = (int8_t)clamp(x.ra[k], -100, 100);
    }
}
