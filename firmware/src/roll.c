/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the piano roll (SEQ in MPE mode, FELUCCA_ROLL). One take of up to 512 steps (32 bars of 1/16) and up to
 * ROLL_MAX notes, chords as they come. Every note keeps its own gestures as the Seaboard played it: STRIKE (its
 * velocity, through the STRIKE curve as played), 16 points over its length of GLIDE (pitch bend), PRESS (pressure) and
 * SLIDE (CC74), and LIFT (its release velocity).
 *
 * Time: ROLL_TPS ticks a 1/16 step (a tick is div_samples(2) / ROLL_TPS samples: the tempo, the external clock as the
 * sequencer's); the take loops at its LENGTH. It plays and records only in MPE mode, on the part the Seaboard plays
 * (song.sel when the take was recorded: roll.h.trk), with the transport (seq.c events_block: roll_block). The 4 x 64
 * step sequencer keeps playing; in MPE mode REC records into the roll, not into the steps.
 *
 * Playback: each note on its own channel (core.h MCH_ROLL + k, ROLL_NCH of them, the longest-sounding one taken when
 * all are busy), its points interpolated into that channel every block, so it bends, swells and slides as played, and
 * its LIFT on the channel as it ends. A note from the FM-1's keys (RF_PLAIN) plays as a key would, on no channel.
 *
 * Recording (the part armed and playing; seq.c input_on / input_on_mch / input_off call roll_rec_on / roll_rec_off):
 * each finger samples its channel every tick, halving its samples when 32 are taken (a long note: every 2nd tick,
 * 4th ..), and becomes a note when let go (its samples over 16 points, its start through QUANT). MODE:
 *   OVERDUB  the new notes join the take
 *   REPLACE  what the play position passes is gone, but for what this pass recorded
 *   GESTURE  no new notes: the newest finger's PRESS, SLIDE and GLIDE written into the notes playing, where they are
 * The take lives in RAM (.pool); SAVE writes it to flash (roll_store.c), it loads at power-on. Included by seq.c,
 * after gest_lane.c */
#if FELUCCA_ROLL
#define ROLL_TPS 8u                                 /* ticks a 1/16 step */
#define ROLL_STEPS_MAX 512u
#define ROLL_STEPS_DEF 128u                         /* (8 bars) */
#define ROLL_PTS 16u
#define ROLL_MAX 192u
#define ROLL_FING 10u                               /* fingers recorded at once */
#define ROLL_RAW 32u                                /* a finger's samples before they halve */
enum { RF_NEW = 1, RF_PLAIN = 2 };                  /* roll_note_t.flags: recorded in this pass; from the keys */
enum { RL_OVERDUB, RL_REPLACE, RL_GESTURE, RL_NMODE };
enum { RQ_OFF, RQ_32, RQ_16, RQ_8, RQ_4, RQ_N };
static const uint8_t RQ_TICKS[RQ_N] = {0, ROLL_TPS / 2u, ROLL_TPS, 2u * ROLL_TPS, 4u * ROLL_TPS};
typedef struct {
    uint16_t start, len;                            /* ticks */
    uint8_t note, strike, lift, flags;
    int16_t bend[ROLL_PTS];                         /* signed 14 bits, as midi_channel_t.bend */
    uint8_t press[ROLL_PTS], slide[ROLL_PTS];
} roll_note_t;
_Static_assert(sizeof(roll_note_t) == 72u, "roll note layout (roll_store.c)");
typedef struct {
    uint16_t steps, n;                              /* LENGTH (16..512, whole bars), notes */
    uint8_t quant, mode, trk;                       /* QUANT (RQ_), MODE (RL_), the part it plays */
    uint8_t rpn, semis, cents;                      /* the recorded fingers' bend range (midi_channel_t) */
    uint8_t rsv[6];
} roll_head_t;
_Static_assert(sizeof(roll_head_t) == 16u, "roll head layout (roll_store.c)");
typedef struct {
    roll_head_t h;
    roll_note_t note[ROLL_MAX];
} roll_take_t;
static roll_take_t roll __attribute__((section(".pool")));   /* (zeroed at boot: roll_init) */
typedef struct {
    uint8_t on, mch, note, vel, n, every, cnt, rsv;
    uint16_t start, rsv2;
    int16_t b[ROLL_RAW];
    uint8_t a[ROLL_RAW], s[ROLL_RAW];
} roll_fing_t;
static roll_fing_t rfing[ROLL_FING] __attribute__((section(".pool")));
static struct {
    uint16_t idx, end;                              /* the note, the tick it ends */
    uint8_t on, note, plain, rsv;
} rvo[ROLL_NCH];
static struct {
    uint32_t pos;                                   /* samples into the tick */
    uint16_t tick;                                  /* the tick playing */
    uint8_t run, rec, full, dirty;                  /* playing; recording; a note did not fit; not as saved */
    uint8_t saved, drop;                            /* a take is in flash; notes moved (the UI's pick dropped) */
    volatile uint32_t gen;                          /* every change of the take (the UI's redraw) */
} roll_rs;

static void roll_init(void);
static void roll_ready(void)                        /* (a take with no LENGTH yet: before roll_boot, the host's tests) */
{
    if (roll.h.steps < 16u)
        roll_init();
}
static uint32_t roll_ticks(void) { return (uint32_t)(roll.h.steps < 16u ? 16u : roll.h.steps) * ROLL_TPS; }
static int roll_mpe(void) { return song.g[G_ROUTE] == ROUTE_MPE; }
/* the bend range the take plays with (semitones): its fingers' RPN 0 if recorded, else MENU > MIDI > BEND RNG (voice.c) */
static uint32_t roll_semis(void) { return roll.h.rpn && roll.h.semis ? roll.h.semis : (mpe_bend ? mpe_bend : 48u); }
static track_t *roll_trk(void) { return &trk[roll.h.trk % NPART]; }
static int roll_recording(void) { return roll_mpe() && rec_on(&trk[song.sel % NPART]); }
static void roll_touch(void) { roll_rs.gen++; roll_rs.dirty = 1; }

static void roll_init(void)                         /* power-on (and roll_clear): an empty take */
{
    memset(&roll.h, 0, sizeof roll.h);
    roll.h.steps = ROLL_STEPS_DEF;
    roll.h.semis = 48;                              /* (the MPE spec's, a Seaboard's) */
    roll.h.trk = (uint8_t)(song.sel % NPART);
    roll_rs.gen++;
}
/* where note r plays at tick t + frac (Q16 of a tick): its points interpolated into channel c */
static void roll_point(const roll_note_t *r, uint32_t t, uint32_t frac, midi_channel_t *c)
{
    uint32_t rel = t >= r->start ? t - r->start : 0u, len = r->len ? r->len : 1u, x, k, w;
    x = ((rel << 16) + frac) / len * (ROLL_PTS - 1u);   /* Q16 points */
    k = x >> 16;
    w = x & 0xFFFFu;
    if (k >= ROLL_PTS - 1u) {
        k = ROLL_PTS - 2u;
        w = 65536u;                                 /* (one whole point: 1 << 16) */
    }
    c->bend = (int16_t)(r->bend[k] + (((int32_t)r->bend[k + 1u] - r->bend[k]) * (int32_t)(w >> 4) >> 12));
    c->at = (uint8_t)(r->press[k] + (((int32_t)r->press[k + 1u] - r->press[k]) * (int32_t)(w >> 4) >> 12));
    c->cc74 = (uint8_t)(r->slide[k] + (((int32_t)r->slide[k + 1u] - r->slide[k]) * (int32_t)(w >> 4) >> 12));
}
static void rvo_stop(uint32_t k)
{
    if (!rvo[k].on)
        return;
    rvo[k].on = 0;
    if (rvo[k].idx < roll.h.n)
        midi_ch[MCH_ROLL + k].lift = roll.note[rvo[k].idx].lift;
    trk_note_off(roll_trk(), rvo[k].note);
}
static void roll_all_off(void)
{
    uint32_t k;
    for (k = 0; k < ROLL_NCH; k++)
        rvo_stop(k);
}
static void roll_start_note(uint32_t i)
{
    roll_note_t *r = &roll.note[i];
    uint32_t k, best = 0, end = (uint32_t)r->start + r->len;
    midi_channel_t *c;
    for (k = 0; k < ROLL_NCH && rvo[k].on; k++)
        ;
    if (k == ROLL_NCH) {                            /* all busy: the one started longest ago */
        for (k = 1; k < ROLL_NCH; k++)
            if (roll.note[rvo[k].idx].start < roll.note[rvo[best].idx].start)
                best = k;
        k = best;
        rvo_stop(k);
    }
    c = &midi_ch[MCH_ROLL + k];
    c->rpn = roll.h.rpn;
    c->semis = roll.h.semis;
    c->cents = roll.h.cents;
    c->lift = 0;
    roll_point(r, r->start, 0, c);
    rvo[k].on = 1;
    rvo[k].idx = (uint16_t)i;
    rvo[k].note = r->note;
    rvo[k].plain = (uint8_t)((r->flags & RF_PLAIN) != 0);
    rvo[k].end = (uint16_t)(end < roll_ticks() ? end : roll_ticks());
    trk_note_on(roll_trk(), r->note, r->strike ? r->strike : 1u, rvo[k].plain ? VOICE_MCH_NONE : MCH_ROLL + k);
}
/* note i out of the take (the last one takes its place; a sounding note ends) */
static void roll_del(uint32_t i)
{
    uint32_t k, last;
    if (i >= roll.h.n)
        return;
    last = roll.h.n - 1u;
    for (k = 0; k < ROLL_NCH; k++)
        if (rvo[k].on && rvo[k].idx == i)
            rvo_stop(k);
    roll.note[i] = roll.note[last];
    for (k = 0; k < ROLL_NCH; k++)
        if (rvo[k].on && rvo[k].idx == last)
            rvo[k].idx = (uint16_t)i;
    roll.h.n = (uint16_t)last;
    roll_rs.drop = 1;
    roll_touch();
}

/* -------------------------------------------------------------- recording --- */
static void rf_sample(roll_fing_t *f)
{
    const midi_channel_t *c = &midi_ch[f->mch < 16u ? f->mch : 0u];
    if (f->n == ROLL_RAW) {                         /* full: every other one, twice as far apart */
        uint32_t i;
        for (i = 0; i < ROLL_RAW / 2u; i++) {
            f->b[i] = f->b[2u * i];
            f->a[i] = f->a[2u * i];
            f->s[i] = f->s[2u * i];
        }
        f->n = ROLL_RAW / 2u;
        f->every = (uint8_t)(f->every * 2u);
    }
    if (f->mch < 16u) {
        f->b[f->n] = c->bend;
        f->a[f->n] = c->at;
        f->s[f->n] = c->cc74;
    } else {
        f->b[f->n] = 0;
        f->a[f->n] = 0;
        f->s[f->n] = 64;
    }
    f->n++;
}
/* a finger down on the roll's part, recording (seq.c input_on: mch VOICE_MCH_NONE, a key) */
static void roll_rec_on(const track_t *t, uint32_t note, uint32_t vel, uint32_t mch)
{
    uint32_t i;
    if (!roll_recording() || t != &trk[song.sel % NPART] || roll.h.mode == RL_GESTURE)
        return;
    if (roll.h.trk != song.sel % NPART) {           /* (the take follows the part the Seaboard plays) */
        roll_all_off();
        roll.h.trk = (uint8_t)(song.sel % NPART);
    }
    for (i = 0; i < ROLL_FING && rfing[i].on; i++)
        ;
    if (i == ROLL_FING)
        return;
    rfing[i].on = 1;
    rfing[i].mch = (uint8_t)(mch < 16u ? mch : 0xFFu);
    rfing[i].note = (uint8_t)note;
    rfing[i].vel = (uint8_t)(vel > 127u ? 127u : vel ? vel : 1u);
    rfing[i].start = roll_rs.tick;
    rfing[i].n = 0;
    rfing[i].every = 1;
    rfing[i].cnt = 0;
    rf_sample(&rfing[i]);
    if (mch < 16u) {                                /* its bend range, for the take */
        const midi_channel_t *c = &midi_ch[mch];
        roll.h.rpn = c->rpn;
        roll.h.semis = c->semis;
        roll.h.cents = c->cents;
    }
}
/* finger f -> a note ending at tick e (its points from its samples) */
static void rf_close(roll_fing_t *f, uint32_t e)
{
    roll_note_t *r;
    uint32_t len, k, total = roll_ticks(), start = f->start, g = RQ_TICKS[roll.h.quant % RQ_N];
    f->on = 0;
    if (roll.h.n >= ROLL_MAX) {
        roll_rs.full = 1;
        return;
    }
    len = e > start ? e - start : 1u;
    r = &roll.note[roll.h.n];
    for (k = 0; k < ROLL_PTS; k++) {                /* point k at k / 15 of the note: sample (k * len / 15) / every */
        uint32_t x = (k * len << 8) / (ROLL_PTS - 1u) / f->every, j = x >> 8, w = x & 255u;
        if (j >= (uint32_t)f->n - 1u) {
            j = (uint32_t)f->n - 1u;
            w = 0;
        }
        if (w && j + 1u < f->n) {
            r->bend[k] = (int16_t)(f->b[j] + (((int32_t)f->b[j + 1u] - f->b[j]) * (int32_t)w >> 8));
            r->press[k] = (uint8_t)(f->a[j] + (((int32_t)f->a[j + 1u] - f->a[j]) * (int32_t)w >> 8));
            r->slide[k] = (uint8_t)(f->s[j] + (((int32_t)f->s[j + 1u] - f->s[j]) * (int32_t)w >> 8));
        } else {
            r->bend[k] = f->b[j];
            r->press[k] = f->a[j];
            r->slide[k] = f->s[j];
        }
    }
    if (g) {                                        /* QUANT: the start on the grid */
        start = (start + g / 2u) / g * g;
        if (start >= total)
            start -= g;
    }
    if (start + len > total)
        len = total - start;
    r->start = (uint16_t)start;
    r->len = (uint16_t)(len ? len : 1u);
    r->note = f->note;
    r->strike = f->vel;
    r->lift = f->mch < 16u ? midi_ch[f->mch].lift : 64u;
    r->flags = (uint8_t)(RF_NEW | (f->mch < 16u ? 0u : RF_PLAIN));
    roll.h.n++;
    roll_touch();
}
static void roll_rec_off(const track_t *t, uint32_t note)
{
    uint32_t i;
    if (t != roll_trk())
        return;
    for (i = 0; i < ROLL_FING; i++)
        if (rfing[i].on && rfing[i].note == note) {
            rf_close(&rfing[i], roll_rs.tick);
            return;
        }
}
static void roll_rec_end(uint32_t e)                 /* every finger recorded: a note ending at tick e */
{
    uint32_t i;
    for (i = 0; i < ROLL_FING; i++)
        if (rfing[i].on)
            rf_close(&rfing[i], e);
}
/* GESTURE: the newest finger of the part, down, written into the points the notes playing are at */
static void roll_gesture(uint32_t t)
{
    uint32_t k, tr = roll.h.trk % NPART, f = glane_fing[tr];
    const midi_channel_t *c;
    if (!f || f > 16u || !midi_ch[f - 1u].owned[tr])
        return;
    c = &midi_ch[f - 1u];
    for (k = 0; k < ROLL_NCH; k++)
        if (rvo[k].on && !rvo[k].plain && rvo[k].idx < roll.h.n) {
            roll_note_t *r = &roll.note[rvo[k].idx];
            uint32_t len = r->len ? r->len : 1u, rel = t > r->start ? t - r->start : 0u,
                     p = (rel * (ROLL_PTS - 1u) + len / 2u) / len;
            p = p < ROLL_PTS ? p : ROLL_PTS - 1u;
            r->bend[p] = c->bend;
            r->press[p] = c->at;
            r->slide[p] = c->cc74;
            roll_touch();
        }
}

/* ------------------------------------------------------------- the clock --- */
static void roll_at(uint32_t t)                     /* tick t begins */
{
    uint32_t i, k, rec = roll_recording();
    if (rec != roll_rs.rec) {
        if (rec) {                                  /* a take begins: on the part the Seaboard plays */
            if (roll.h.trk != song.sel % NPART) {
                roll_all_off();
                roll.h.trk = (uint8_t)(song.sel % NPART);
            }
        } else
            roll_rec_end(t);
        roll_rs.rec = (uint8_t)rec;
    }
    for (i = 0; i < ROLL_FING; i++)                 /* the fingers' samples */
        if (rfing[i].on && ++rfing[i].cnt >= rfing[i].every) {
            rfing[i].cnt = 0;
            rf_sample(&rfing[i]);
        }
    for (k = 0; k < ROLL_NCH; k++)                  /* the notes ending here */
        if (rvo[k].on && rvo[k].end <= t)
            rvo_stop(k);
    if (rec && roll.h.mode == RL_REPLACE)           /* REPLACE: what starts here goes (not this pass's) */
        for (i = roll.h.n; i--;)
            if (roll.note[i].start == t && !(roll.note[i].flags & RF_NEW))
                roll_del(i);
    for (i = 0; i < roll.h.n; i++)                  /* the notes starting here */
        if (roll.note[i].start == t && roll.note[i].note < 128u)
            roll_start_note(i);
    if (rec && roll.h.mode == RL_GESTURE)
        roll_gesture(t);
}
static void roll_wrap(void)                         /* the end of the take: from its top again */
{
    uint32_t i;
    roll_rec_end(roll_ticks());
    roll_all_off();
    for (i = 0; i < roll.h.n; i++)
        roll.note[i].flags &= (uint8_t)~RF_NEW;
    roll_rs.tick = 0;
}
static void roll_stop(void)                         /* (the transport stopped, MPE mode left) */
{
    uint32_t i;
    if (roll_rs.rec)
        roll_rec_end(roll_rs.tick);
    roll_rs.rec = 0;
    for (i = 0; i < ROLL_FING; i++)
        rfing[i].on = 0;
    roll_all_off();
    for (i = 0; i < roll.h.n; i++)
        roll.note[i].flags &= (uint8_t)~RF_NEW;
    roll_rs.run = 0;
    roll_rs.tick = 0;
    roll_rs.pos = 0;
}
/* every block (seq.c events_block), with the sequencer's samples (the external clock's too) */
static __attribute__((noinline)) void roll_block(uint32_t n)
{
    uint32_t tl, k;
    if (!roll_mpe() || !song.playing || chain.running) {
        if (roll_rs.run)
            roll_stop();
        return;
    }
    roll_ready();
    tl = div_samples(2) / ROLL_TPS;
    tl = tl ? tl : 1u;
    if (!roll_rs.run) {
        roll_rs.run = 1;
        roll_rs.tick = 0;
        roll_rs.pos = 0;
        roll_at(0);
    } else {
        roll_rs.pos += n;
        while (roll_rs.pos >= tl) {
            roll_rs.pos -= tl;
            if (++roll_rs.tick >= roll_ticks())
                roll_wrap();
            roll_at(roll_rs.tick);
        }
    }
    for (k = 0; k < ROLL_NCH; k++)                  /* the notes playing: where their points are now */
        if (rvo[k].on && !rvo[k].plain && rvo[k].idx < roll.h.n)
            roll_point(&roll.note[rvo[k].idx], roll_rs.tick, (roll_rs.pos << 16) / tl, &midi_ch[MCH_ROLL + k]);
}

/* --------------------------------------------- editing (the UI, the editor) --- */
static void fm1_irq_off(void);                      /* (fm1_irq.h; the host's tests: their own) */
static void fm1_irq_on(void);
static void roll_edit_begin(void) { fm1_irq_off(); }
static void roll_edit_end(void)
{
    roll_touch();
    fm1_irq_on();
}
static void roll_quiet(uint32_t i)                     /* note i sounding: it ends (its pitch, its time changing) */
{
    uint32_t k;
    for (k = 0; k < ROLL_NCH; k++)
        if (rvo[k].on && rvo[k].idx == i)
            rvo_stop(k);
}
static void roll_clear(void)
{
    roll_edit_begin();
    roll_all_off();
    roll.h.n = 0;
    roll_rs.full = 0;
    roll_rs.drop = 1;
    roll_edit_end();
}
/* note a glides into note b: b starts where a ends (2 ticks) and a's GLIDE ends on b's pitch, its own first point or its row
 * (0.3 semitones): the web's GLIDE connector */
static int roll_joined(const roll_note_t *a, const roll_note_t *b)
{
    int32_t sm = (int32_t)roll_semis(), end = (int32_t)a->start + a->len, pa = (int32_t)a->note * 8192 + a->bend[15] * sm, d, e;
    if (a == b || (a->flags & RF_PLAIN) || (b->flags & RF_PLAIN) || (a->bend[15] < 16 && a->bend[15] > -16) ||
        (int32_t)b->start - end > 2 || end - (int32_t)b->start > 2)
        return 0;
    d = (int32_t)b->note * 8192 + b->bend[0] * sm - pa;
    e = (int32_t)b->note * 8192 - pa;
    return (d < 2458 && d > -2458) || (e < 2458 && e > -2458);
}
/* the start of note i on the QUANT grid (1/16 with QUANT OFF); a glide connector stays joined: a note gliding into i ends
 * where i now starts, and i (gliding into another) keeps its end */
static void roll_quantize(uint32_t i)
{
    static uint8_t into[ROLL_MAX];
    uint32_t g = RQ_TICKS[roll.h.quant % RQ_N], s, j, n = 0, end = 0;
    roll_note_t *r;
    if (i >= roll.h.n)
        return;
    r = &roll.note[i];
    g = g ? g : ROLL_TPS;
    s = ((uint32_t)r->start + g / 2u) / g * g;
    if (s >= roll_ticks())
        s -= g;
    if (s == r->start)
        return;
    for (j = 0; j < roll.h.n; j++) {
        if (roll_joined(&roll.note[j], r))
            into[n++] = (uint8_t)j;
        else if (!end && roll_joined(r, &roll.note[j]))
            end = (uint32_t)r->start + r->len;
    }
    roll_edit_begin();
    roll_quiet(i);
    r->start = (uint16_t)s;
    if (end > s)
        r->len = (uint16_t)(end - s);
    for (j = 0; j < n; j++)
        if (s > roll.note[into[j]].start) {
            roll_quiet(into[j]);
            roll.note[into[j]].len = (uint16_t)(s - roll.note[into[j]].start);
        }
    roll_edit_end();
}
/* the peak of a gesture of note r (0 PRESS, 1 SLIDE, 2 GLIDE: |bend|, 0..8192) */
static uint32_t roll_peak_ptr(const roll_note_t *r, uint32_t g)
{
    uint32_t k, m = 0, v;
    for (k = 0; k < ROLL_PTS; k++) {
        v = g == 0u ? r->press[k] : g == 1u ? r->slide[k] : (uint32_t)(r->bend[k] < 0 ? -r->bend[k] : r->bend[k]);
        m = v > m ? v : m;
    }
    return m;
}
static uint32_t roll_peak(uint32_t i, uint32_t g) { return roll_peak_ptr(&roll.note[i % ROLL_MAX], g); }
/* a gesture of note i scaled so its peak becomes `to` (a flat 0 PRESS or SLIDE: set to `to`) */
static void roll_scale(uint32_t i, uint32_t g, uint32_t to)
{
    roll_note_t *r;
    uint32_t k, pk;
    if (i >= roll.h.n)
        return;
    r = &roll.note[i];
    pk = roll_peak(i, g);
    roll_edit_begin();
    for (k = 0; k < ROLL_PTS; k++) {
        if (g == 0u)
            r->press[k] = (uint8_t)clamp(pk ? (int32_t)((uint32_t)r->press[k] * to / pk) : (int32_t)to, 0, 127);
        else if (g == 1u)
            r->slide[k] = (uint8_t)clamp(pk ? (int32_t)((uint32_t)r->slide[k] * to / pk) : (int32_t)to, 0, 127);
        else
            r->bend[k] = (int16_t)clamp(pk ? r->bend[k] * (int32_t)to / (int32_t)pk : 0, -8192, 8191);
    }
    roll_edit_end();
}
#endif
