/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork: the recorded gestures (seq.c gest_lane.c) kept with a project: one flash object per project slot (storage.c
 * OBJ_GEST0 + slot) and one for the autosave (OBJ_GEST0 + 4), each an A/B pair at the top of user sample slot 3. Saved
 * when the project is saved (and erased with it), loaded when it is loaded; a project without one has no gestures.
 *
 *   "GLN1", then per track: rpn semis cents (its bend range), a 2-byte length, then its two lanes, each the 256 samples
 *   as tokens: 0nnnnnnn n + 1 empty samples (1..128); 1mmmmmmm a sample whose fields in m (bit 0 bend, 2 bytes 7 + 7
 *   bits of bend + 8192; bit 1 PRESS; 2 SLIDE; 3 LIFT; for the part's controls lane bit 0 pressure, 1 MOD WHEEL, 2
 *   EXPRESSION, 3..5 which of them the sample holds) follow, the others as the sample before.
 * A record that would not fit (3840 bytes: about 4 tracks of a gesture on every quarter step) keeps what fits and says
 * GESTURES CUT SHORT. Included by project.c */
#if defined(GL_SUB) && defined(ST_PAYLOAD_MAX)
#define GLS_MAGIC 0x314E4C47u                        /* "GLN1" */
static uint8_t gls_buf[ST_PAYLOAD_MAX] __attribute__((aligned(4), section(".pool")));
static uint32_t gls_n, gls_cut;
static int gest_store_has(uint32_t obj);
static void gls_b(uint32_t v)
{
    if (gls_n < sizeof gls_buf)
        gls_buf[gls_n++] = (uint8_t)v;
    else
        gls_cut = 1;
}
static void gls_empty(uint32_t *e)
{
    while (*e) {
        uint32_t r = *e > 128u ? 128u : *e;
        gls_b(r - 1u);
        *e -= r;
    }
}
/* track tr's two lanes into gls_buf; nothing past the end (the rest: empty) */
static void gls_track(uint32_t tr)
{
    uint32_t i, e = 0, at0 = gls_n, k;
    int32_t pb = -1, pa = -1, pc = -1, pl = -1, qa = -1, qm = -1, qe = -1;
    gls_b(glane_rng[tr][0]), gls_b(glane_rng[tr][1]), gls_b(glane_rng[tr][2]);
    gls_b(0), gls_b(0);                              /* (its length, below) */
    for (i = 0; i < GL_N && !gls_cut; i++) {
        const glane_t *g = &glane[tr][i];
        uint32_t m = 0, b;
        if (g->bend == GL_EMPTY) {
            e++;
            continue;
        }
        gls_empty(&e);
        b = (uint32_t)(g->bend - GL_OFS + 8192) & 0x3FFFu;
        m |= (int32_t)b != pb ? 1u : 0u;
        m |= (int32_t)g->at != pa ? 2u : 0u;
        m |= (int32_t)g->cc74 != pc ? 4u : 0u;
        m |= (int32_t)g->lift != pl ? 8u : 0u;
        if (gls_n + 6u > sizeof gls_buf) {
            gls_cut = 1;
            break;
        }
        gls_b(0x80u | m);
        if (m & 1u)
            gls_b(b & 127u), gls_b(b >> 7);
        if (m & 2u)
            gls_b(g->at);
        if (m & 4u)
            gls_b(g->cc74);
        if (m & 8u)
            gls_b(g->lift);
        pb = (int32_t)b, pa = g->at, pc = g->cc74, pl = g->lift;
    }
    gls_empty(&e);
    for (i = 0, e = 0; i < GL_N && !gls_cut; i++) {  /* the part's controls */
        const glane_cc_t *g = &glane_cc[tr][i];
        uint32_t m;
        if (!g->set) {
            e++;
            continue;
        }
        gls_empty(&e);
        m = (uint32_t)g->set << 3 | ((int32_t)g->at != qa ? 1u : 0u) | ((int32_t)g->mw != qm ? 2u : 0u) |
            ((int32_t)g->ex_off != qe ? 4u : 0u);
        if (gls_n + 5u > sizeof gls_buf) {
            gls_cut = 1;
            break;
        }
        gls_b(0x80u | m);
        if (m & 1u)
            gls_b(g->at);
        if (m & 2u)
            gls_b(g->mw);
        if (m & 4u)
            gls_b(g->ex_off);
        qa = g->at, qm = g->mw, qe = g->ex_off;
    }
    gls_empty(&e);
    k = gls_n - at0 - 5u;
    gls_buf[at0 + 3u] = (uint8_t)k;
    gls_buf[at0 + 4u] = (uint8_t)(k >> 8);
}
/* every track's gestures -> gls_buf (gls_n bytes); 0 = there are none */
static int gls_pack(void)
{
    uint32_t tr, any = 0;
    gls_n = gls_cut = 0;
    gls_b(GLS_MAGIC & 255u), gls_b(GLS_MAGIC >> 8 & 255u), gls_b(GLS_MAGIC >> 16 & 255u), gls_b(GLS_MAGIC >> 24);
    for (tr = 0; tr < NTRK; tr++) {
        any |= glane_any[tr];
        if (gls_n + 5u <= sizeof gls_buf)
            gls_track(tr);
    }
    return (int)any;
}
/* gls_buf (n bytes) -> the lanes; a record that is not one (or none): no gestures */
static void gls_unpack(uint32_t n)
{
    uint32_t tr, p = 4, i, lane;
    for (tr = 0; tr < NTRK; tr++)
        glane_clear(tr);
    if (n < 4u || (gls_buf[0] | gls_buf[1] << 8 | (uint32_t)gls_buf[2] << 16 | (uint32_t)gls_buf[3] << 24) != GLS_MAGIC)
        return;
    for (tr = 0; tr < NTRK && p + 5u <= n; tr++) {
        uint32_t len = gls_buf[p + 3u] | (uint32_t)gls_buf[p + 4u] << 8, end;
        glane_rng[tr][0] = gls_buf[p], glane_rng[tr][1] = gls_buf[p + 1u], glane_rng[tr][2] = gls_buf[p + 2u];
        p += 5u;
        end = p + len <= n ? p + len : n;
        for (lane = 0; lane < 2u; lane++) {
            uint32_t b = 8192u, at = 0, cc = 64u, lf = 0;
            for (i = 0; i < GL_N && p < end;) {
                uint32_t t = gls_buf[p++], m;
                if (t < 0x80u) {
                    i += t + 1u;
                    continue;
                }
                m = t & 0x7Fu;
                if (!lane) {
                    if ((m & 1u) && p + 2u <= end)
                        b = gls_buf[p] | (uint32_t)gls_buf[p + 1u] << 7, p += 2u;
                    if ((m & 2u) && p < end)
                        at = gls_buf[p++];
                    if ((m & 4u) && p < end)
                        cc = gls_buf[p++];
                    if ((m & 8u) && p < end)
                        lf = gls_buf[p++];
                    glane[tr][i].bend = (int16_t)((int32_t)b - 8192 + GL_OFS);
                    glane[tr][i].at = (uint8_t)at, glane[tr][i].cc74 = (uint8_t)cc, glane[tr][i].lift = (uint8_t)lf;
                } else {
                    if ((m & 1u) && p < end)
                        at = gls_buf[p++];
                    if ((m & 2u) && p < end)
                        b = gls_buf[p++];        /* (b: the MOD WHEEL here) */
                    if ((m & 4u) && p < end)
                        lf = gls_buf[p++];       /* (lf: the EXPRESSION's) */
                    glane_cc[tr][i].at = (uint8_t)at, glane_cc[tr][i].mw = (uint8_t)b, glane_cc[tr][i].ex_off = (uint8_t)lf;
                    glane_cc[tr][i].set = (uint8_t)(m >> 3 & 7u);
                }
                glane_any[tr] = 1;
                i++;
            }
            if (!lane)
                b = 0, at = 0, lf = 0;
        }
        p = end;
    }
}
/* save the gestures as object obj (an empty record: none) ; 0 ok */
static int gest_store_save(uint32_t obj)
{
    int any = gls_pack(), rc;
    if (!any && !gest_store_has(obj))
        return 0;                                    /* (nothing recorded, nothing kept: no flash write) */
    rc = st_save(obj, gls_buf, any ? gls_n : 0u);
    if (!rc && gls_cut)
        ui_message("GESTURES CUT SHORT");
    return rc;
}
static int gest_store_has(uint32_t obj)              /* a record with gestures in it */
{
    st_hdr_t h;
    return st_current(obj, &h) >= 0 && h.len > 0u;
}
static void gest_store_load(uint32_t obj)
{
    int n = st_load(obj, gls_buf, sizeof gls_buf);
    gls_unpack(n > 0 ? (uint32_t)n : 0u);
}
#else
static int gest_store_save(uint32_t obj) { (void)obj; return 0; }
static void gest_store_load(uint32_t obj) { (void)obj; }
static int gest_store_has(uint32_t obj) { (void)obj; return 0; }
#endif
