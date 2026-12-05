/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the piano roll's take in flash (roll.c, FELUCCA_ROLL). One take, two copies of ROLL_FL_SECS sectors in the
 * recorded gestures' flash (eng_sample.c GEST_FL_LO..GEST_FL_HI, the top of user sample slot 3; FELUCCA_ROLL builds
 * keep no gesture lanes there): copy A at GEST_FL_LO, copy B ROLL_FL_COPY above. As storage.c's objects: the payload
 * (roll_head_t, then its notes) from offset 256 of the copy's first sector, the commit record (st_hdr_t, its own magic
 * and type) at offset 0 last; the valid copy with the newer sequence wins, so a save cut short keeps the take before.
 * SAVE writes the copy that is not the current one; it loads at power-on (roll_boot) and on REVERT (roll_load).
 * Saving stops the audio for the erases (storage_hw.c): only with the transport stopped. Included by project.c */
#if FELUCCA_ROLL
#define ROLL_MAGIC 0x314C4F52u                       /* "ROL1" */
#define ROLL_TYPE 0x524Cu
#define ROLL_BYTES_MAX (sizeof(roll_head_t) + ROLL_MAX * sizeof(roll_note_t))
static uint32_t roll_bytes(void) { return (uint32_t)(sizeof(roll_head_t) + roll.h.n * sizeof(roll_note_t)); }
static int roll_head_ok(const roll_head_t *h)
{
    return h->n <= ROLL_MAX && h->steps >= 16u && h->steps <= ROLL_STEPS_MAX && !(h->steps % 16u) &&
           h->quant < RQ_N && h->mode < RL_NMODE && h->trk < NPART && h->semis <= 96u && h->cents <= 99u;
}
static void roll_fix(void)                           /* (a loaded take: every note inside the take's bounds) */
{
    uint32_t i;
    for (i = roll.h.n; i--;) {
        roll_note_t *r = &roll.note[i];
        r->flags &= RF_PLAIN;
        if (r->note > 127u || r->start >= ROLL_STEPS_MAX * ROLL_TPS || !r->len) {
            roll.note[i] = roll.note[roll.h.n - 1u];
            roll.h.n--;
            continue;
        }
        if ((uint32_t)r->start + r->len > ROLL_STEPS_MAX * ROLL_TPS)
            r->len = (uint16_t)(ROLL_STEPS_MAX * ROLL_TPS - r->start);
        r->strike = r->strike > 127u ? 127u : r->strike ? r->strike : 1u;
        r->lift &= 127u;
        {
            uint32_t k;
            for (k = 0; k < ROLL_PTS; k++) {
                r->press[k] &= 127u;
                r->slide[k] &= 127u;
                r->bend[k] = (int16_t)clamp(r->bend[k], -8192, 8191);
            }
        }
    }
}
#if FELUCCA_FLASH
#define ROLL_FL_SECS 4u
#define ROLL_FL_COPY (ROLL_FL_SECS * ST_SECTOR)
_Static_assert(ROLL_BYTES_MAX <= ROLL_FL_COPY - ST_PAYLOAD_OFF, "a take fits a copy");
_Static_assert(GEST_FL_LO + 2u * ROLL_FL_COPY <= GEST_FL_HI, "both copies inside the gestures' flash");
static int roll_hdr(uint32_t copy, st_hdr_t *h)      /* copy's commit record valid, its payload's CRC too: 0 */
{
    uint8_t b[256];
    uint32_t base = GEST_FL_LO + copy * ROLL_FL_COPY, off, c = 0xFFFFFFFFu;
    if (!flash_ok || st_read(base, h, sizeof *h) || h->magic != ROLL_MAGIC || h->type != ROLL_TYPE || h->slot != copy ||
        h->len < sizeof(roll_head_t) || h->len > ROLL_BYTES_MAX || h->hcrc != st_crc32(h, sizeof *h - 4u))
        return -1;
    for (off = 0; off < h->len; off += sizeof b) {
        uint32_t n = h->len - off > sizeof b ? sizeof b : h->len - off;
        if (st_read(base + ST_PAYLOAD_OFF + off, b, n))
            return -1;
        c = st_crc32_add(c, b, n);
    }
    return ~c == h->crc ? 0 : -1;
}
static int roll_current(st_hdr_t *h)                 /* the newest valid copy, -1 none */
{
    st_hdr_t a, b;
    int va = roll_hdr(0, &a) == 0, vb = roll_hdr(1, &b) == 0;
    if (vb && (!va || (b.seq != a.seq && b.seq - a.seq < 0x80000000u))) {
        *h = b;
        return 1;
    }
    if (va) {
        *h = a;
        return 0;
    }
    return -1;
}
/* the saved take -> RAM (stopped: nothing plays it). 0 loaded, 1 none saved (the take as it was) */
static int roll_load(void)
{
    st_hdr_t h;
    roll_head_t hd;
    int c = roll_current(&h);
    uint32_t base;
    if (c < 0)
        return 1;
    base = GEST_FL_LO + (uint32_t)c * ROLL_FL_COPY + ST_PAYLOAD_OFF;
    if (st_read(base, &hd, sizeof hd) || !roll_head_ok(&hd) || h.len != sizeof hd + hd.n * sizeof(roll_note_t))
        return 1;
    roll_all_off();
    if (st_read(base + sizeof hd, roll.note, hd.n * sizeof(roll_note_t)))
        return 1;
    roll.h = hd;
    roll_fix();
    roll_rs.dirty = 0;
    roll_rs.saved = 1;
    roll_rs.drop = 1;
    roll_rs.gen++;
    return 0;
}
/* the take -> flash. 0 saved, 1 refused (playing), 2 the flash failed */
static int roll_save(void)
{
    st_hdr_t h;
    int cur;
    uint32_t to, base, len = roll_bytes(), off, k;
    if (transport_busy())
        return 1;
    if (!flash_ok)
        return 2;
    cur = roll_current(&h);
    to = cur == 0 ? 1u : 0u;
    base = GEST_FL_LO + to * ROLL_FL_COPY;
    for (k = 0; k < ROLL_FL_SECS; k++)
        if (st_erase(base + k * ST_SECTOR))
            return 2;
    for (off = 0; off < len; off += 256u) {          /* the head, then the notes, a page at a time (RAM sources) */
        uint32_t n = len - off > 256u ? 256u : len - off;
        if (st_prog(base + ST_PAYLOAD_OFF + off, (const uint8_t *)&roll + off, n))
            return 2;
    }
    h.magic = ROLL_MAGIC;
    h.type = ROLL_TYPE;
    h.slot = (uint16_t)to;
    h.seq = cur < 0 ? 1u : h.seq + 1u;
    h.len = len;
    h.crc = st_crc32(&roll, len);
    h.rsv[0] = h.rsv[1] = 0xFFFFFFFFu;
    h.hcrc = st_crc32(&h, sizeof h - 4u);
    if (st_prog(base, &h, sizeof h) || roll_hdr(to, &h))   /* the commit record, last; read back */
        return 2;
    roll_rs.dirty = 0;
    roll_rs.saved = 1;
    return 0;
}
#else
static roll_take_t roll_ram __attribute__((section(".pool")));   /* (no flash: a RAM copy, the host's tests) */
static int roll_load(void)
{
    if (!roll_rs.saved)
        return 1;
    roll_all_off();
    memcpy(&roll, &roll_ram, sizeof roll);
    roll_rs.dirty = 0;
    roll_rs.drop = 1;
    roll_rs.gen++;
    return 0;
}
static int roll_save(void)
{
    if (transport_busy())
        return 1;
    memcpy(&roll_ram, &roll, sizeof roll);
    roll_rs.dirty = 0;
    roll_rs.saved = 1;
    return 0;
}
#endif
static void roll_boot(void)                          /* power-on: the saved take, else an empty one */
{
    roll_init();
    roll_rs.saved = 0;
    (void)roll_load();
}
#else
static void roll_boot(void) {}
#endif
