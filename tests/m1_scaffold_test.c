/* SPDX-License-Identifier: GPL-3.0-only
 * M1 scaffold tests (Phase 2): stable ID, registration, serialization recognition,
 * unavailable-engine handling. No DSP. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#define PROJ_HOST 1
#include "../firmware/src/project.c"

static int check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}

int main(void)
{
    int bad = 0;
    uint32_t i;

    bad += check("ENGI_M1 == 14", ENGI_M1 == 14u);
    bad += check("NENGINES == 15 (stable namespace)", NENGINES == 15u);
    bad += check("ENGINES[14] is M1", !strcmp(ENGINES[ENGI_M1]->name, "M1"));
    bad += check("M1 is known", eng_known(ENGI_M1));
    bad += check("M1 is avail (scaffold build)", eng_avail(ENGI_M1));
    bad += check("M1 eng_ok (scaffold build)", eng_ok(ENGI_M1));

    {
        static const char *nm[8] = {"SHAPE","MORPH","DETUNE","SUB","WIDTH","FOLD","NOISE","COLOR"};
        static const int16_t mn[8] = {0,0,-64,0,0,0,0,0};
        static const int16_t mx[8] = {127,127,63,127,127,127,127,127};
        static const int16_t df[8] = {0,32,0,0,64,0,0,64};
        int ok = 1;
        for (i = 0; i < 8; i++) {
            const param_desc_t *d = &ENGINES[ENGI_M1]->edit[i];
            ok &= d->label && !strcmp(d->label, nm[i]);
            ok &= d->min == mn[i] && d->max == mx[i] && d->def == df[i];
        }
        bad += check("M1 E0-E7 labels/ranges/defaults locked", ok);
    }
    bad += check("M1 mem == 0 (D5)", ENGINES[ENGI_M1]->mem == 0);
    bad += check("M1 npresets >= 1", ENGINES[ENGI_M1]->npresets >= 1);

    {
        int has_m1 = 0, has_dig = 0, has_slice = 0;
        for (i = 0; i < NENG_SHOWN; i++) {
            uint32_t e = ENGINE_ORDER[i];
            if (e == ENGI_M1) has_m1 = 1;
            if (e == ENGI_DIGITAL) has_dig = 1;
            if (e == ENGI_SLICE) has_slice = 1;
        }
        bad += check("ENGINE_ORDER contains M1", has_m1);
        bad += check("ENGINE_ORDER excludes DIGITAL when !FELUCCA_FM4", !FELUCCA_FM4 ? !has_dig : has_dig);
#if FELUCCA_SLICE
        bad += check("ENGINE_ORDER contains SLICE when built", has_slice);
#else
        bad += check("ENGINE_ORDER excludes SLICE when !FELUCCA_SLICE", !has_slice);
#endif
    }
    {
        int ok = 1;
        for (i = 0; i < NENG_SHOWN; i++) ok &= eng_ok(ENGINE_ORDER[i]);
        bad += check("all ENGINE_ORDER engines eng_ok", ok);
    }

#if !FELUCCA_FM4
    bad += check("DIGITAL known but !avail when !FELUCCA_FM4", eng_known(ENGI_DIGITAL) && !eng_avail(ENGI_DIGITAL));
#endif

    {
        project_t p, q;
        memset(&p, 0, sizeof p);
        p.magic = PROJ_MAGIC; p.size = sizeof p;
        for (i = 0; i < G_COUNT; i++) p.g[i] = GP[i].def;
        p.sel = 0; p.parts = NPART; p.phys = PROJ_PHYS;
        for (i = 0; i < NTRK; i++) {
            uint32_t k;
            p.t[i].engine = ENGI_M1;
            p.t[i].preset = 0;
            for (k = 0; k < P_COUNT; k++) p.t[i].p[k] = TP[k].def;
            p.t[i].p[P_E0] = 10; p.t[i].p[P_E1] = 20; p.t[i].p[P_E4] = 64; p.t[i].p[P_E7] = 100;
        }
        p.sum = proj_hash(&p, sizeof p - 4u);
        bad += check("project with M1 passes proj_engines_ok", proj_engines_ok(&p));
        bad += check("project with M1 passes proj_ok", proj_ok(&p));
        memset(&q, 0, sizeof q);
        bad += check("project with M1 imports", proj_import(&q, &p, sizeof p));
        bad += check("project with M1 preserves engine ID 14", q.t[0].engine == ENGI_M1 && q.t[1].engine == ENGI_M1);
        bad += check("project with M1 preserves E params", q.t[0].p[P_E0] == 10 && q.t[0].p[P_E1] == 20 &&
                                                             q.t[0].p[P_E4] == 64 && q.t[0].p[P_E7] == 100);
    }

    {
        project_t p, q;
        memset(&p, 0, sizeof p);
        p.magic = PROJ_MAGIC; p.size = sizeof p; p.parts = NPART; p.phys = PROJ_PHYS;
        for (i = 0; i < G_COUNT; i++) p.g[i] = GP[i].def;
        for (i = 0; i < NTRK; i++) { uint32_t k; p.t[i].engine = 0; for (k = 0; k < P_COUNT; k++) p.t[i].p[k] = TP[k].def; }
        p.t[0].engine = (uint8_t)NENGINES; /* unknown */
        p.sum = proj_hash(&p, sizeof p - 4u);
        memset(&q, 0, sizeof q);
        bad += check("project with unknown engine >= NENGINES rejected", !proj_import(&q, &p, sizeof p));
    }

    bad += check("eng_idx(14) == 14", eng_idx(ENGI_M1) == ENGI_M1);
    bad += check("eng_idx(NENGINES) == 0 (safe fallback)", eng_idx(NENGINES) == 0u);

    printf("\n%d failure(s)\n", bad);
    return bad ? 1 : 0;
}
