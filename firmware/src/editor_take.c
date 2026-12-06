/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the piano roll's take over the editor (web/seq.html; EDITOR_PROTOCOL.md "ARBI: TAKE (83)"). Included
 * by editor.c. The take in RAM (roll.c) read, edited note by note, saved (roll_store.c) and reverted.
 *   head (in every reply after op, rc): LENGTH in bars (1..32), n (2 x 7 bits), QUANT, MODE, the part, BEND range
 *     (semitones, as the take plays: its fingers' RPN 0, else MENU > MIDI > BEND RNG), flags (bit 0 a take saved, 1 changed since, 2 a note did not fit, 3 playing, 4 recording, 5 MPE
 *     mode), the tick playing (2 x 7 bits), a change count (7 bits: read the notes again when it moves), ROLL_MAX
 *     (2 x 7 bits)
 *   a note (ED_TAKE_NOTE bytes): start, len (ticks, 2 x 7 bits each), note, strike, lift, flags (bit 0 from the keys),
 *     16 x GLIDE (v14), 16 x PRESS, 16 x SLIDE
 *   op 8 PLAY / STOP (1 byte: 1 play, 0 stop), as the PLAY button: the head's flag 3 follows a block later */
#if FELUCCA_ROLL
enum { ED_TAKE = 83 };
#define ED_TAKE_NOTE 72u
#define ED_TAKE_PER 8u                               /* notes in one reply (ed_out) */
static void ed_take_head(void)
{
    ed_b(roll.h.steps / 16u);
    ed_b(roll.h.n); ed_b(roll.h.n >> 7);
    ed_b(roll.h.quant); ed_b(roll.h.mode); ed_b(roll.h.trk);
    ed_b(roll_semis());                              /* the range the take plays with (voice.c: the RPN 0 recorded, else BEND RNG) */
    ed_b((roll_rs.saved ? 1u : 0u) | (roll_rs.dirty ? 2u : 0u) | (roll_rs.full ? 4u : 0u) | (roll_rs.run ? 8u : 0u) | (roll_rs.rec ? 16u : 0u) |
         (roll_mpe() ? 32u : 0u));
    ed_b(roll_rs.tick); ed_b(roll_rs.tick >> 7);
    ed_b(roll_rs.gen);
    ed_b(ROLL_MAX); ed_b(ROLL_MAX >> 7);
}
static void ed_take_note(const roll_note_t *r)
{
    uint32_t k;
    ed_b(r->start); ed_b(r->start >> 7); ed_b(r->len); ed_b(r->len >> 7);
    ed_b(r->note); ed_b(r->strike); ed_b(r->lift); ed_b((r->flags & RF_PLAIN) ? 1u : 0u);
    for (k = 0; k < ROLL_PTS; k++)
        ed_v(r->bend[k]);
    for (k = 0; k < ROLL_PTS; k++)
        ed_b(r->press[k]);
    for (k = 0; k < ROLL_PTS; k++)
        ed_b(r->slide[k]);
}
/* a note from the wire (b: ED_TAKE_NOTE bytes); 0: it fits the take */
static int ed_take_get(roll_note_t *r, const uint8_t *b)
{
    uint32_t k, s = b[0] | (uint32_t)b[1] << 7, l = b[2] | (uint32_t)b[3] << 7;
    if (s >= roll_ticks() || !l || b[4] > 127u)
        return 1;
    memset(r, 0, sizeof *r);
    r->start = (uint16_t)s;
    r->len = (uint16_t)(s + l > ROLL_STEPS_MAX * ROLL_TPS ? ROLL_STEPS_MAX * ROLL_TPS - s : l);
    r->note = b[4];
    r->strike = b[5] ? b[5] : 1u;
    r->lift = b[6];
    r->flags = (b[7] & 1u) ? RF_PLAIN : 0u;
    for (k = 0; k < ROLL_PTS; k++) {
        r->bend[k] = (int16_t)ed_rv(b + 8u + 2u * k);
        r->press[k] = b[40u + k];
        r->slide[k] = b[56u + k];
    }
    return 0;
}
static int ed_take_handle(uint32_t cmd, const uint8_t *a, uint32_t n)
{
    uint32_t op, rc = 0, i, idx;
    if (cmd != ED_TAKE)
        return 0;
    roll_ready();
    op = n ? a[0] : 0u;
    idx = n >= 3u ? a[1] | (uint32_t)a[2] << 7 : 0u;
    if (op == 1u && n == 4u) {                       /* GET: notes from idx, at most ED_TAKE_PER */
        uint32_t c = a[3] < ED_TAKE_PER ? a[3] : ED_TAKE_PER;
        c = idx < roll.h.n ? (roll.h.n - idx < c ? roll.h.n - idx : c) : 0u;
        ed_b(1); ed_b(0); ed_take_head();
        ed_b(idx); ed_b(idx >> 7); ed_b(c);
        for (i = 0; i < c; i++)
            ed_take_note(&roll.note[idx + i]);
        return 1;
    }
    if (op == 2u && n == 4u) {                       /* LENGTH (bars), QUANT, MODE */
        roll_edit_begin();
        roll.h.steps = (uint16_t)(clamp(a[1], 1, (int32_t)(ROLL_STEPS_MAX / 16u)) * 16);
        roll.h.quant = (uint8_t)(a[2] < RQ_N ? a[2] : roll.h.quant);
        roll.h.mode = (uint8_t)(a[3] < RL_NMODE ? a[3] : roll.h.mode);
        roll_edit_end();
    } else if (op == 3u && n == 3u + ED_TAKE_NOTE) {   /* PUT: note idx replaced (idx n: added) */
        roll_note_t r;
        if (idx > roll.h.n || ed_take_get(&r, a + 3))
            rc = 1;
        else if (idx == roll.h.n && roll.h.n >= ROLL_MAX)
            rc = 5;
        else {
            roll_edit_begin();
            if (idx < roll.h.n)
                roll_quiet(idx);
            roll.note[idx] = r;
            if (idx == roll.h.n)
                roll.h.n++;
            roll_edit_end();
        }
    } else if (op == 4u && n == 3u) {                /* DELETE note idx (the last one takes its place) */
        if (idx >= roll.h.n)
            rc = 1;
        else {
            roll_edit_begin();
            roll_del(idx);
            roll_edit_end();
        }
    } else if (op == 5u && n == 1u) {
        roll_clear();
    } else if (op == 6u && n == 1u) {                /* SAVE (the transport stopped first, as PROJECT) */
        rc = ed_flash_stop() || roll_save() ? 2u : 0u;
    } else if (op == 7u && n == 1u) {                /* REVERT: the saved take */
        rc = ed_flash_stop() ? 2u : roll_load() ? 1u : 0u;
    } else if (op == 8u && n == 2u) {                /* PLAY (1) / STOP (0): the transport, as the FM-1's PLAY button */
        transport_req = a[1] ? 1u : 2u;
    } else if (!(op == 0u && n <= 1u))
        rc = 1;
    ed_b(op); ed_b(rc); ed_take_head();
    return 1;
}
#else
static int ed_take_handle(uint32_t cmd, const uint8_t *a, uint32_t n) { (void)cmd; (void)a; (void)n; return 0; }
#endif
