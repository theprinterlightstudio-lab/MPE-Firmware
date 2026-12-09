/* SPDX-License-Identifier: GPL-3.0-only
 * ARBI MPE 1: the Equator2-style factory sounds (firmware/src/e2_presets.h, made by tools/eq2_to_arbi.py; e2_presets.c).
 * ANALOG's engine stays the submodule's (its first 12 places: SLOOP 2.8.5's sounds since Dec 2026); every extra record names a preset that exists;
 * a load gives the sound its extra parameters, curves and gesture routes; an older sound, a user preset and a sound
 * saved in place (gest_tab) are untouched by them. */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

static int same_preset(const preset_t *a, const preset_t *b)
{
    return str_eq(a->name, b->name) && !memcmp(a->e, b->e, sizeof a->e) && !memcmp(a->env, b->env, sizeof a->env) &&
           a->fenv == b->fenv && a->mono == b->mono && !memcmp(a->fx, b->fx, sizeof a->fx) && a->pat == b->pat;
}

static int load(uint32_t eng, uint32_t k)
{
    track_t *t = TSEL;
    if (t->eng_req % NENGINES != eng)
        set_engine_of(t, eng);
    apply_preset_to(t, k);
    return t->preset == k;
}

int main(void)
{
    const engine_t *a = ENGINES[0], *b = analog_base(), *m = ENGINES[14];
    uint32_t i, k, ok;
    int bad = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    ui_power_on();
    song.playing = 0;

    {   /* (Dec 2026: SLOOP 2.8.5's sounds in the submodule's 12 places, its other 10 after the E2 sounds) */
        static const preset_t SA[] = {SLOOP_ANALOG_A}, SB[] = {SLOOP_ANALOG_B};
        ok = b->npresets == E2_ANALOG_BASE && NELEM(SA) == E2_ANALOG_BASE;
        for (i = 0; ok && i < NELEM(SA); i++)
            ok = same_preset(&a->presets[i], &SA[i]);
        for (i = 0; ok && i < NELEM(SB); i++)
            ok = same_preset(&a->presets[E2_ANALOG_BASE + E2_ANALOG_N + i], &SB[i]);
        bad += check("e2: ANALOG's first 12 presets are SLOOP's in the submodule's places, SLOOP's rest after the E2 sounds", ok);
    }
    bad += check("e2: ANALOG is the submodule's engine (name, pages, knobs, render) with the sounds appended",
                 str_eq(a->name, b->name) && !memcmp(a->edit, b->edit, sizeof a->edit) && a->render == b->render &&
                 a->note_on == b->note_on && a->desc == b->desc && !memcmp(a->knob, b->knob, sizeof a->knob) &&
                 a->keep == b->keep && a->npresets == E2_ANALOG_BASE + E2_ANALOG_N + SLOOP_ANALOG_NB);
    bad += check("e2: M1 keeps its 7 presets first and adds the rest", m->npresets == E2_M1_BASE + E2_M1_N &&
                 str_eq(m->presets[0].name, "INIT") && str_eq(m->presets[6].name, "BREATH"));

    {
        e2_extra_t x;
        uint32_t pos = 0, n = 0, seen[2] = {0, 0};
        ok = 1;
        while (e2_next(&pos, &x)) {
            const engine_t *e = ENGINES[x.eng];
            n++;
            ok &= x.preset < e->npresets && x.preset >= (x.eng ? E2_M1_BASE : E2_ANALOG_BASE);
            seen[x.eng ? 1 : 0]++;
            for (k = 0; k < x.np; k++)
                ok &= x.pv[k][0] < P_E0;
            for (k = 0; k < GEST_N; k++)
                ok &= x.rt[k] <= GRT_MAX;
        }
        bad += check("e2: every packed record names an appended preset; its parameters are common ones, its routes valid",
                     ok && pos == sizeof E2_PACK && n == E2_N && seen[0] == E2_ANALOG_N && seen[1] == E2_M1_N);
    }

    ok = 1;
    for (i = 0; i < 2u; i++) {
        const engine_t *e = i ? m : a;
        uint32_t j;
        for (k = 0; k < e->npresets; k++) {
            ok &= strlen(e->presets[k].name) >= 1 && strlen(e->presets[k].name) <= 12u;
            for (j = 0; j < k; j++)
                ok &= !str_eq(e->presets[j].name, e->presets[k].name);
        }
    }
    bad += check("e2: every ANALOG / M1 name fits 12 characters and is its engine's only one", ok);

    {
        e2_extra_t x;
        uint32_t pos = 0, tr = trk_index(TSEL);
        ok = 1;
        while (ok && e2_next(&pos, &x)) {
            ok &= load(x.eng, x.preset);
            for (k = 0; k < x.np; k++)
                ok &= TSEL->p[x.pv[k][0]] == param_fit(param_desc_of(x.eng, x.pv[k][0]), (int8_t)x.pv[k][1]);
            ok &= !memcmp(mpe_gest[tr], x.gest, GEST_BYTES);
            for (k = 0; k < GEST_N; k++)
                ok &= mpe_rt[tr][k] == x.rt[k] && mpe_ra[tr][k] == x.ra[k];
            if (!ok)
                printf("e2:   %s %u (%s) loads wrong\n", ENGINES[x.eng]->name, x.preset, ENGINES[x.eng]->presets[x.preset].name);
        }
    }
    bad += check("e2: each sound loads its filter TYPE / LFO / INSERT / matrix, its curves and its gesture routes", ok);

    {
        uint32_t tr = trk_index(TSEL);
        uint8_t zero[GEST_BYTES] = {0};
        load(0, E2_ANALOG_BASE);                 /* an E2 sound, then an older one: nothing of it stays */
        load(0, 0);
        ok = !memcmp(mpe_gest[tr], zero, GEST_BYTES) && TSEL->p[P_FTYPE] == TP[P_FTYPE].def &&
             TSEL->p[P_M1SRC] == TP[P_M1SRC].def && TSEL->p[P_LRATE] == TP[P_LRATE].def;
        for (k = 0; k < GEST_N; k++)
            ok &= mpe_rt[tr][k] == GRT_DEF && mpe_ra[tr][k] == 0;
        bad += check("e2: SAW LEAD after an E2 sound: no curves, default routes, default TYPE / matrix / LFO", ok);

        {   /* M1's OSC 3 (core.h P_O3*): an E2 sound with a third layer, then INIT: OSC 3 off again */
            e2_extra_t x;
            uint32_t pos = 0, n3 = 0, j;
            ok = 1;
            while (e2_next(&pos, &x))
                for (j = 0; j < x.np; j++)
                    if (x.pv[j][0] == P_O3LVL && x.eng == 14u) {
                        n3++;
                        ok &= load(14, x.preset) && TSEL->p[P_O3LVL] == (int8_t)x.pv[j][1] && TSEL->p[P_O3LVL] > 0;
                        ok &= load(14, 0) && TSEL->p[P_O3LVL] == 0 && TSEL->p[P_O3TUN] == 0 && TSEL->p[P_O3FIN] == 0 &&
                              TSEL->p[P_O3WAV] == 0;
                    }
            printf("e2:   %u M1 sounds with an OSC 3\n", n3);
            bad += check("e2: an M1 sound with OSC 3 sets it; INIT after it has OSC 3 off (LEVEL 0, SAW, TUNE / FINE 0)",
                         ok && n3 >= 8u);
        }
        load(14, E2_M1_BASE);
        TSEL->user = 1;                          /* as a user preset's load (upreset.c: the record's own curves) */
        memset(mpe_gest[tr], 0x5a, GEST_BYTES);
        gest_tab_load(TSEL);
        ok = mpe_gest[tr][0] == 0x5a;
        TSEL->user = 0;
        bad += check("e2: a user preset of the same number keeps its own curves (the record is for factory sounds)", ok);
    }
    return bad ? 1 : 0;
}
