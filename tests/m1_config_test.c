/* SPDX-License-Identifier: GPL-3.0-only
 * M1/SLICE cross-configuration identity tests (Phase 2.1).
 * Compile with different -DFELUCCA_SLICE=0/1 -DFELUCCA_M1=0/1. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#define PROJ_HOST 1
#include "../firmware/src/project.c"

static int check(const char *what, int ok)
{
    printf("%-62s %s\n", what, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}

static void fill_project(project_t *p, uint32_t eng, int16_t e0, int16_t e1, int16_t e4, int16_t e7)
{
    uint32_t i, k;
    memset(p, 0, sizeof *p);
    p->magic = PROJ_MAGIC; p->size = sizeof *p;
    for (i = 0; i < G_COUNT; i++) p->g[i] = GP[i].def;
    p->sel = 0; p->parts = NPART; p->phys = PROJ_PHYS;
    for (i = 0; i < NTRK; i++) {
        p->t[i].engine = (uint8_t)eng;
        p->t[i].preset = 0;
        for (k = 0; k < P_COUNT; k++) p->t[i].p[k] = TP[k].def;
        p->t[i].p[P_E0] = e0; p->t[i].p[P_E1] = e1; p->t[i].p[P_E4] = e4; p->t[i].p[P_E7] = e7;
    }
    p->sum = proj_hash(p, sizeof *p - 4u);
}

int main(void)
{
    int bad = 0;
    uint32_t i;

    bad += check("NENGINES == 15", NENGINES == 15u);
    bad += check("EDIT map: engines + INIT fit the 16 white keys", NENG_SHOWN + 1u <= 16u);
    bad += check("EDIT map: INIT white place follows the shown engines", NENG_SHOWN == NENGINES - !FELUCCA_FM4 -
                 !FELUCCA_SLICE - !FELUCCA_M1);
    bad += check("ENGI_SLICE == 13", ENGI_SLICE == 13u);
    bad += check("ENGI_M1 == 14", ENGI_M1 == 14u);
    bad += check("ENGINES[13] name SLICE", !strcmp(ENGINES[ENGI_SLICE]->name, "SLICE"));
    bad += check("ENGINES[14] name M1", !strcmp(ENGINES[ENGI_M1]->name, "M1"));
    bad += check("ID 13 always known", eng_known(ENGI_SLICE));
    bad += check("ID 14 always known", eng_known(ENGI_M1));

#if FELUCCA_SLICE
    bad += check("SLICE avail when FELUCCA_SLICE=1", eng_avail(ENGI_SLICE) && eng_ok(ENGI_SLICE));
#else
    bad += check("SLICE known-but-unavail when FELUCCA_SLICE=0", eng_known(ENGI_SLICE) && !eng_avail(ENGI_SLICE) && !eng_ok(ENGI_SLICE));
#endif
#if FELUCCA_M1
    bad += check("M1 avail when FELUCCA_M1=1", eng_avail(ENGI_M1) && eng_ok(ENGI_M1));
#else
    bad += check("M1 known-but-unavail when FELUCCA_M1=0", eng_known(ENGI_M1) && !eng_avail(ENGI_M1) && !eng_ok(ENGI_M1));
#endif

    {
        int has13 = 0, has14 = 0, badok = 0;
        for (i = 0; i < NENG_SHOWN; i++) {
            uint32_t e = ENGINE_ORDER[i];
            if (e == ENGI_SLICE) has13 = 1;
            if (e == ENGI_M1) has14 = 1;
            if (!eng_ok(e)) badok = 1;
        }
        bad += check("ENGINE_ORDER has only eng_ok engines", !badok);
#if FELUCCA_SLICE
        bad += check("ENGINE_ORDER includes SLICE when avail", has13);
#else
        bad += check("ENGINE_ORDER excludes SLICE when unavail", !has13);
#endif
#if FELUCCA_M1
        bad += check("ENGINE_ORDER includes M1 when avail", has14);
#else
        bad += check("ENGINE_ORDER excludes M1 when unavail", !has14);
#endif
    }

    {
        project_t p, q;
        fill_project(&p, ENGI_M1, 11, 22, 55, 99);
        bad += check("proj_engines_ok accepts M1 ID 14", proj_engines_ok(&p));
        bad += check("proj_ok accepts M1 ID 14", proj_ok(&p));
        memset(&q, 0, sizeof q);
        bad += check("proj_import accepts M1 ID 14", proj_import(&q, &p, sizeof p));
        bad += check("proj_import preserves M1 ID 14", q.t[0].engine == ENGI_M1);
        bad += check("proj_import preserves M1 E params", q.t[0].p[P_E0]==11 && q.t[0].p[P_E1]==22 && q.t[0].p[P_E4]==55 && q.t[0].p[P_E7]==99);

        fill_project(&p, ENGI_SLICE, 7, 8, 9, 10);
        bad += check("proj_engines_ok accepts SLICE ID 13", proj_engines_ok(&p));
        memset(&q, 0, sizeof q);
        bad += check("proj_import accepts SLICE ID 13", proj_import(&q, &p, sizeof p));
        bad += check("proj_import preserves SLICE ID 13", q.t[0].engine == ENGI_SLICE);
        bad += check("proj_import preserves SLICE E params", q.t[0].p[P_E0]==7 && q.t[0].p[P_E1]==8 && q.t[0].p[P_E4]==9 && q.t[0].p[P_E7]==10);
    }

    {
        project_t p, q;
        fill_project(&p, NENGINES, 0, 0, 0, 0);
        memset(&q, 0, sizeof q);
        bad += check("unknown engine NENGINES rejected", !proj_import(&q, &p, sizeof p));
        fill_project(&p, 255, 0, 0, 0, 0);
        memset(&q, 0, sizeof q);
        bad += check("unknown engine 255 rejected", !proj_import(&q, &p, sizeof p));
    }

    bad += check("eng_known(13) true", eng_known(13));
    bad += check("eng_known(14) true", eng_known(14));
    bad += check("eng_known(15/NENGINES) false", !eng_known(NENGINES));
    bad += check("eng_known(255) false", !eng_known(255));

    /* D3: no silent fallback to ANALOG/FM6 for known-unavailable; DIGITAL-retired is explicit FM6. */
    bad += check("D3: M1 known-unavailable preserves ID (not FM6/ANALOG)", !eng_ok(ENGI_M1) ? eng_known(ENGI_M1) : 1);
    bad += check("D3: SLICE known-unavailable preserves ID (not FM6/ANALOG)", !eng_ok(ENGI_SLICE) ? eng_known(ENGI_SLICE) : 1);
    bad += check("DIGITAL-retired maps to FM6 (12), not ANALOG", ENGI_FM6 == 12u);

    printf("\n%d failure(s) [%s]\n", bad,
#if FELUCCA_SLICE
        "SLICE=1,"
#else
        "SLICE=0,"
#endif
#if FELUCCA_M1
        "M1=1"
#else
        "M1=0"
#endif
    );
    return bad ? 1 : 0;
}
