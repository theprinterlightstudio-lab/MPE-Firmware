/* SPDX-License-Identifier: GPL-3.0-only
 * Runtime validation for M1 Phase 2.1 R6->R7 settings migration. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define main hostsim_main
#include "hostsim.c"
#undef main

/* ---- minimal real-layout deps for settings_persist.c ---- */
#define PANEL_MAGIC 0x50414E35u
enum { B_FX, B_SCL, B_ENV, B_LFO, B_EDIT, B_GLO, B_HOME, B_SAVE, B_ARP, B_SEQ, B_PLAY, B_REC,
       B_OCTDN, B_OCTUP, NB };
enum { EN_SELECT, EN_ALGO, EN_PRESET, EN_K1, EN_K2, EN_K3, EN_K4, NE };
typedef struct { uint32_t magic; uint8_t btn[NB]; uint8_t enc[NE]; int8_t dir[NE]; } panel_t;
static panel_t panel;

#define SETTINGS_MAGIC 0x53455434u
static struct { uint32_t magic, palette, lowcut, zoom; } settings;
static uint8_t settings_hold = 1, settings_leds = 0;
static uint32_t palette_to_stored(uint32_t p) { return p; }
static uint32_t palette_from_stored(uint32_t p) { return p; }
static uint32_t hold_to_stored(uint32_t old, uint32_t h) { (void)old; return h; }
static uint32_t hold_from_stored(uint32_t v) { (void)v; return 1; }
static uint32_t leds_to_stored(uint32_t old, uint32_t l) { (void)old; return l; }
static uint32_t leds_from_stored(uint32_t v) { (void)v; return 0; }

#define GEST_TAB_N 1
#define GEST_TAB_E 1408u
#define GEST_BYTES 24u
static uint8_t gest_tab[1408], mpe_gest_glob[24], gest_rt[320];
/* rec_mode, mpe_src_slide, mpe_src_press, kv_on, kv_curve declared in core.h */
#define FELUCCA_BT 0
static uint8_t bt_off; static uint16_t bt_mem;

#define FELUCCA_FAVORITES 1
static struct { uint8_t factory[16][32]; uint32_t user, filter; uint8_t ml[32]; } favorites;
static uint8_t *favorites_ml(void) { return favorites.ml; }
static void favorites_ml_bind(void) { ml_tab_resolve = favorites_ml; }

#include "../firmware/src/settings_persist.c"

static int check(const char *what, int ok) { printf("%-62s %s\n", what, ok ? "ok" : "FAIL"); return ok ? 0 : 1; }

static void fill_pat(uint8_t *p, uint8_t base) { uint32_t i; for (i = 0; i < 32; i++) p[i] = (uint8_t)(base + i * 7u); }
static int is_zero(const uint8_t *p, uint32_t n) { uint32_t i; for (i=0;i<n;i++) if (p[i]) return 0; return 1; }

int main(void)
{
    int bad = 0;
    uint8_t pat[32], pat2[32];
    fill_pat(pat, 3); fill_pat(pat2, 11);

    /* 1) Genuine R6 fixture: ML in factory[14], no favorites.ml field on disk.
     * Build a real R6 on-disk layout: tail (gest_tab onward) is 32 bytes earlier. */
    {
        persist_t p;
        int n = (int)(sizeof(persist_t) - sizeof(p.favorites.ml)); /* old6 size */
        uint32_t tail = (uint32_t)(sizeof p.gest_tab + sizeof p.gest_glob + sizeof p.mpe_more + sizeof p.gest_rt);
        memset(&p, 0, sizeof p);
        p.magic = 0x50455236u;
        memcpy(p.favorites.factory[14], pat, 32);
        p.favorites.factory[2][0] = 0xA5;
        p.favorites.factory[2][1] = 0x5A;
        p.favorites.user = 0x1234u;
        p.favorites.filter = 1;
        p.gest_tab[0] = 1; p.gest_tab[3] = 2;
        p.gest_glob[0] = 7;
        p.mpe_more[0] = 1;
        p.gest_rt[0] = 9;
        /* Pack to R6 on-disk layout (shift tail down over ml). */
        memmove((uint8_t *)&p.favorites.ml, (uint8_t *)&p.gest_tab, tail);
        memset((uint8_t *)&p + n, 0, sizeof(p) - (uint32_t)n);
        {
            int rc = settings_import(&p, n);
            bad += check("R6 import accepted", rc == 1 || rc == 2);
            bad += check("R6 magic upgraded to R7", p.magic == PERSIST_MAGIC);
            bad += check("R6 ML migrated to favorites.ml", memcmp(p.favorites.ml, pat, 32) == 0);
            bad += check("R6 old factory[14] cleared", is_zero(p.favorites.factory[14], 32));
            bad += check("R6 unrelated factory favorites intact", p.favorites.factory[2][0]==0xA5 && p.favorites.factory[2][1]==0x5A);
            bad += check("R6 unrelated user/filter intact", p.favorites.user==0x1234u);
            bad += check("R6 tail gest_tab preserved", p.gest_tab[0] == 1 && p.gest_tab[3] == 2);
            bad += check("R6 tail gest_glob preserved", p.gest_glob[0] == 7);
            bad += check("R6 tail mpe_more preserved", p.mpe_more[0] == 1);
            bad += check("R6 tail gest_rt preserved", p.gest_rt[0] == 9);
        }
    }

    /* 5-8) Save migrated R7, reload, repeat - idempotent */
    {
        persist_t p;
        memset(&p, 0, sizeof p);
        p.magic = 0x50455236u;
        memcpy(p.favorites.factory[14], pat, 32);
        settings_import(&p, (int)(sizeof(persist_t) - sizeof(p.favorites.ml)));
        settings_export(&p);
        bad += check("migrated export is R7 magic", p.magic == PERSIST_MAGIC);
        bad += check("migrated export keeps ML", memcmp(p.favorites.ml, pat, 32) == 0);
        bad += check("migrated export keeps factory[14] clear", is_zero(p.favorites.factory[14], 32));
        {
            persist_t r1 = p, r2;
            bad += check("R7 reload accepted", settings_import(&r1, (int)sizeof(r1)) != 0);
            bad += check("R7 reload preserves ML", memcmp(r1.favorites.ml, pat, 32) == 0);
            bad += check("R7 reload preserves factory[14] clear", is_zero(r1.favorites.factory[14], 32));
            settings_export(&r1);
            r2 = r1;
            bad += check("R7 second reload accepted", settings_import(&r2, (int)sizeof(r2)) != 0);
            bad += check("R7 second reload preserves ML", memcmp(r2.favorites.ml, pat, 32) == 0);
            bad += check("R7 second reload preserves factory[14] clear", is_zero(r2.favorites.factory[14], 32));
            bad += check("no remigration corruption: ML unchanged", memcmp(r1.favorites.ml, r2.favorites.ml, 32) == 0);
        }
    }

    /* 9) Missing/malformed/partially initialized legacy data */
    {
        persist_t p;
        memset(&p, 0, sizeof p);
        p.magic = 0x50455236u;
        /* factory[14] all zero = no assignments */
        bad += check("R6 empty ML imports", settings_import(&p, (int)(sizeof(persist_t)-sizeof(p.favorites.ml))) != 0);
        bad += check("R6 empty ML gives zero ml", is_zero(p.favorites.ml, 32));
        bad += check("R6 empty ML factory[14] clear", is_zero(p.favorites.factory[14], 32));

        memset(&p, 0, sizeof p);
        bad += check("zeroed/garbage blob rejected or safe", settings_import(&p, (int)sizeof(p)) == 0 || p.magic == PERSIST_MAGIC);

        memset(&p, 0, sizeof p);
        p.magic = 0x50455236u;
        bad += check("R6 wrong size rejected", settings_import(&p, 123) == 0);
    }

    /* 10) Fresh R7 install works correctly */
    {
        persist_t p;
        memset(&p, 0, sizeof p);
        p.magic = PERSIST_MAGIC;
        memcpy(p.favorites.ml, pat2, 32);
        memset(p.favorites.factory[14], 0x11, 32); /* legitimate M1 favorites in R7 */
        bad += check("fresh R7 imports", settings_import(&p, (int)sizeof(p)) == 1);
        bad += check("fresh R7 ML preserved", memcmp(p.favorites.ml, pat2, 32) == 0);
        bad += check("fresh R7 factory[14] M1 favorites preserved", p.favorites.factory[14][0]==0x11 && p.favorites.factory[14][31]==0x11);
        settings_export(&p);
        bad += check("fresh R7 export/import idempotent", settings_import(&p, (int)sizeof(p)) == 1 && memcmp(p.favorites.ml, pat2, 32)==0);
    }

    printf("\n%d failure(s)\n", bad);
    return bad ? 1 : 0;
}
