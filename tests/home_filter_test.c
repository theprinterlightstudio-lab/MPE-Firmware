/* SPDX-License-Identifier: GPL-3.0-only
 * HOME FILTER page (FAM_TRK, GR_HOMEFLT): engine-aware resolver, dynamic labels,
 * UNAVAIL handling. No persistence, no MIDI CC feedback loop. */
#define main hostsim_main
#include "hostsim.c"
#undef main

static int check(const char *what, int ok)
{
    printf("%-60s %s\n", what, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}

static int16_t *pg_val(const page_t *pg, uint32_t slot, const param_desc_t **dp)
{
    int16_t *vp = 0;
    *dp = page_desc(pg, slot, &vp);
    return vp;
}

int main(void)
{
    int bad = 0;
    static const page_t PG = {"FILTER", FAM_TRK, SC_TRACK, GR_HOMEFLT, {0xFF, 0xFF, 0xFF, 0xFF}};
    uint32_t i;
    track_t *t = &trk[0];

    host_tracks_init();
    song.sel = 0;

    /* slot 0/1 follow MIDI_CC_ENG (CC74/CC71 refs), slot 2 is P_ED_FLT, slot 3 verified DRV/SAT only */
    struct { uint32_t eng; uint32_t s0, s1, s2, s3; const char *n0, *n1, *n3; } c[] = {
        {0u,  P_E4, P_E5, P_ED_FLT, P_E6, "CUT", "RES", "DRV"}, /* ANALOG */
        {1u,  0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0, 0, 0},      /* DIGITAL/FM4_GONE in this build */
        {2u,  P_E2, 0xFFFFu, P_ED_FLT, 0xFFFFu, "DCW", 0, 0},    /* PHASE */
        {3u,  P_E7, 0xFFFFu, P_ED_FLT, 0xFFFFu, "TONE", 0, 0},   /* LOFI */
        {4u,  P_E4, 0xFFFFu, P_ED_FLT, P_E6, "CUT", 0, "DRV"},   /* SAMPLE */
        {5u,  0xFFFFu, P_E6, P_ED_FLT, 0xFFFFu, 0, "Q", 0},      /* VOICE */
        {6u,  P_E5, P_E6, P_ED_FLT, 0xFFFFu, "CUT", "RES", 0},   /* TRIO */
        {7u,  0xFFFFu, 0xFFFFu, P_ED_FLT, P_E6, 0, 0, "DRV"},     /* WHEEL */
        {8u,  P_E7, 0xFFFFu, P_ED_FLT, 0xFFFFu, "TONE", 0, 0},   /* GRAIN */
        {9u,  P_E2, 0xFFFFu, P_ED_FLT, 0xFFFFu, "BRIT", 0, 0},   /* PHYS */
        {10u, P_E2, 0xFFFFu, P_ED_FLT, P_E7, "TONE", 0, "DRV"},  /* DRUM */
        {11u, P_E2, P_E3, P_ED_FLT, 0xFFFFu, "FREQ", "RES", 0},  /* NOISE */
        {12u, P_E2, 0xFFFFu, P_ED_FLT, 0xFFFFu, "MLVL", 0, 0},   /* FM6 */
        {13u, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0, 0, 0},     /* SLICE when !FELUCCA_SLICE, else TONE */
        {14u, 0xFFFFu, 0xFFFFu, P_ED_FLT, 0xFFFFu, 0, 0, 0},     /* M1 scaffold: no CC74/71/DRV, P_ED_FLT common */
    };
#if FELUCCA_SLICE
    c[13].s0 = P_E7; c[13].s2 = P_ED_FLT; c[13].n0 = "TONE";
#endif

    for (i = 0; i < 15u; i++) {
        const param_desc_t *d;
        int16_t *vp;
        char what[64];
        uint32_t got[4];
        t->eng_req = (uint8_t)c[i].eng;
        got[0] = home_filter_pid(0, t);
        got[1] = home_filter_pid(1, t);
        got[2] = home_filter_pid(2, t);
        got[3] = home_filter_pid(3, t);
        sprintf(what, "eng %u slot0", i); bad += check(what, got[0] == c[i].s0);
        sprintf(what, "eng %u slot1", i); bad += check(what, got[1] == c[i].s1);
        sprintf(what, "eng %u slot2 P_ED_FLT/UNAVAIL", i); bad += check(what, got[2] == c[i].s2);
        sprintf(what, "eng %u slot3 DRV/UNAVAIL", i); bad += check(what, got[3] == c[i].s3);

        vp = pg_val(&PG, 0, &d);
        sprintf(what, "eng %u slot0 desc/vp", i);
        bad += check(what, (got[0] == 0xFFFFu) ? (d == 0 && vp == 0) : (d && vp == &t->p[got[0]]));
        vp = pg_val(&PG, 1, &d);
        sprintf(what, "eng %u slot1 desc/vp", i);
        bad += check(what, (got[1] == 0xFFFFu) ? (d == 0 && vp == 0) : (d && vp == &t->p[got[1]]));
        vp = pg_val(&PG, 2, &d);
        sprintf(what, "eng %u slot2 desc/vp", i);
        bad += check(what, (got[2] == 0xFFFFu) ? (d == 0 && vp == 0) : (d && vp == &t->p[P_ED_FLT]));
        vp = pg_val(&PG, 3, &d);
        sprintf(what, "eng %u slot3 desc/vp", i);
        bad += check(what, (got[3] == 0xFFFFu) ? (d == 0 && vp == 0) : (d && vp == &t->p[got[3]]));

        if (got[0] != 0xFFFFu) { vp = pg_val(&PG, 0, &d); sprintf(what, "eng %u slot0 label", i); bad += check(what, d && c[i].n0 && !strcmp(d->label, c[i].n0)); }
        if (got[1] != 0xFFFFu) { vp = pg_val(&PG, 1, &d); sprintf(what, "eng %u slot1 label", i); bad += check(what, d && c[i].n1 && !strcmp(d->label, c[i].n1)); }
        if (got[2] != 0xFFFFu) { vp = pg_val(&PG, 2, &d); sprintf(what, "eng %u slot2 common FLT desc", i); bad += check(what, d && !strcmp(d->label, "FLT")); }
        if (got[3] != 0xFFFFu) { vp = pg_val(&PG, 3, &d); sprintf(what, "eng %u slot3 label", i); bad += check(what, d && c[i].n3 && !strcmp(d->label, c[i].n3)); }
    }

    /* engine switching: resolver follows TSEL engine */
    t->eng_req = 0; /* ANALOG */
    bad += check("switch ANALOG->PHASE slot0 CUT->DCW", home_filter_pid(0, &trk[0]) == P_E4);
    t->eng_req = 2; /* PHASE */
    bad += check("switch PHASE slot0 DCW", home_filter_pid(0, &trk[0]) == P_E2);
    bad += check("switch PHASE slot1 UNAVAIL", home_filter_pid(1, &trk[0]) == 0xFFFFu);

    /* P_ED_FLT is common track param, editable when engine avail */
    t->eng_req = 0;
    t->p[P_ED_FLT] = 12;
    {
        const param_desc_t *d; int16_t *vp = pg_val(&PG, 2, &d);
        bad += check("FLT ENV uses P_ED_FLT vp", vp == &t->p[P_ED_FLT] && *vp == 12);
    }

    /* M1 scaffold: CC74/CC71/DRV UNAVAIL, P_ED_FLT is common and available */
    t->eng_req = ENGI_M1;
    bad += check("M1 scaffold slots 0/1/3 UNAVAIL, slot2 P_ED_FLT",
                 home_filter_pid(0, t) == 0xFFFFu && home_filter_pid(1, t) == 0xFFFFu &&
                 home_filter_pid(2, t) == P_ED_FLT && home_filter_pid(3, t) == 0xFFFFu);

    /* page identity / placement */
    {
        uint32_t pi = 0, found = 0;
        for (i = 0; i < NPAGES; i++) {
            if (PAGES[i].graph == GR_HOMEFLT) { found = 1; pi = i; break; }
        }
        bad += check("GR_HOMEFLT page exists", found);
        bad += check("GR_HOMEFLT is FAM_TRK SC_TRACK", found && PAGES[pi].fam == FAM_TRK && PAGES[pi].scope == SC_TRACK);
        bad += check("GR_HOMEFLT after CLOCK in HOME cycle", found && pi > 0 && PAGES[pi - 1].fam == FAM_TRK && !strcmp(PAGES[pi - 1].title, "CLOCK"));
        bad += check("GR_HOMEFLT last FAM_TRK page", found && (pi + 1u == NPAGES || PAGES[pi + 1u].fam != FAM_TRK));
    }

    printf("\n%d failure(s)\n", bad);
    return bad ? 1 : 0;
}
