/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork: the gestures recorded with a track (MPE mode). Each track has one expression lane, 4 samples a step: the
 * GLIDE (pitch bend), PRESS (aftertouch) and SLIDE (CC74) of the finger playing that track's newest Seaboard note, and
 * its LIFT (release velocity) where it is let go; STRIKE is the step's own velocity (rec_note).
 * Recording (the track armed and playing): every quarter step, while that finger is down, its expression is written
 * over the sample (DUB and CC ONLY too: a gesture is a performance, as the knobs' motion); REPLACE empties the samples
 * it passes with no finger down. Playback: a step note starts on the track's own play channel (MCH_PLAY + track, core.h
 * midi_ch) when its step holds a sample, and that channel takes each sample as the sequencer passes it, so the note
 * bends, swells and slides as it was played (through the sound's curves, as live). REC held (CLEAR) empties the lane.
 * The part's own controls go with it (the master channel's pressure, CC1 MOD WHEEL and CC11 EXPRESSION: mod.c
 * mod_midi): each one moved during a take is written every quarter step of it, and played back where it was written.
 * The CCs on parameters (the standard map, MIDI LEARN, the Seaboard's faders and XY pad) are the AUTOMATION's (motion.c
 * motion_capture), in every REC MODE. RAM only for now: the project file keeps no lane yet (the project format rework). Included by seq.c, after
 * midi_control.c */
#if !FELUCCA_ROLL
#define GL_SUB 4u
#define GL_N (NSTEP * GL_SUB)
#define GL_EMPTY 0                                  /* (a sample holds the bend + GL_OFS: never 0) */
#define GL_OFS 16384
typedef struct { int16_t bend; uint8_t at, cc74, lift, rsv; } glane_t;
static glane_t glane[NTRK][GL_N] __attribute__((section(".pool")));   /* (the pool: zeroed at boot, empty) */
static uint16_t glane_slot[NTRK];                   /* the sample the sequencer is on, + 1 (0: none yet) */
static uint8_t glane_any[NTRK];                     /* the lane holds a sample */
static uint8_t glane_fing[NTRK];                    /* the finger's channel + 1 (0: none) */
static volatile uint32_t glane_gen;                 /* changes with every sample written or lane cleared (the autosave) */
static uint8_t glane_rng[NTRK][3];                  /* the recorded finger's bend range: rpn, semis, cents */
enum { GC_AT = 1, GC_MW = 2, GC_EX = 4 };
typedef struct { uint8_t at, mw, ex_off, set; } glane_cc_t;  /* set: which of the three the sample holds */
static glane_cc_t glane_cc[NTRK][GL_N] __attribute__((section(".pool")));
static uint8_t glane_cc_last[NTRK][3], glane_cc_touch[NTRK];   /* (a take: the controls moved in it) */

static void glane_clear(uint32_t tr)
{
    uint32_t i;
    tr %= NTRK;
    for (i = 0; i < GL_N; i++) {
        glane[tr][i].bend = GL_EMPTY;
        glane_cc[tr][i].set = 0;
    }
    glane_any[tr] = 0;
    glane_gen++;
}
static void glane_apply(uint32_t tr, const glane_t *g)
{
    midi_channel_t *c = &midi_ch[MCH_PLAY + tr];
    c->bend = (int16_t)(g->bend - GL_OFS);
    c->at = g->at;
    c->cc74 = g->cc74;
    c->lift = g->lift;                              /* (0 but where the finger was let go) */
    c->rpn = glane_rng[tr][0];
    c->semis = glane_rng[tr][1];
    c->cents = glane_rng[tr][2];
}
/* a Seaboard note on track t (seq.c input_on_mch): its finger is the one the lane follows */
static void glane_finger(const track_t *t, uint32_t mch)
{
    glane_fing[trk_index(t)] = (uint8_t)(mch < 16u ? mch + 1u : 0u);
}
/* the channel a step note of t starts on: its play channel when the step holds a sample (MPE mode), else none */
static uint32_t glane_mch(const track_t *t)
{
    uint32_t tr = trk_index(t), k, s = (t->seq_idx % NSTEP) * GL_SUB;
    if (song.g[G_ROUTE] != ROUTE_MPE || !glane_any[tr])
        return VOICE_MCH_NONE;
    for (k = 0; k < GL_SUB; k++)
        if (glane[tr][s + k].bend != GL_EMPTY) {
            glane_apply(tr, &glane[tr][s + k]);
            return MCH_PLAY + tr;
        }
    return VOICE_MCH_NONE;
}
/* the end of seq_tick: the quarter step the sequencer is on; a new one: record it, or play it */
/* the part's controls at sample s: recorded (those moved in this take), else played */
static void glane_cc_tick(track_t *t, uint32_t tr, uint32_t s)
{
    glane_cc_t *g = &glane_cc[tr][s];
    if (rec_on(t)) {
        uint8_t now[3] = {t->at, t->mw, t->ex_off}, k;
        for (k = 0; k < 3u; k++)
            if (now[k] != glane_cc_last[tr][k]) {
                glane_cc_touch[tr] |= (uint8_t)(1u << k);
                glane_cc_last[tr][k] = now[k];
            }
        if (glane_cc_touch[tr]) {
            g->at = t->at;
            g->mw = t->mw;
            g->ex_off = t->ex_off;
            g->set = (uint8_t)((rec_mode == RM_REPLACE ? 0u : g->set) | glane_cc_touch[tr]);
            glane_any[tr] = 1;
            glane_gen++;
            return;
        }
        if (rec_mode == RM_REPLACE)
            g->set = 0;
    }
    if (g->set & GC_AT)
        t->at = g->at;
    if (g->set & GC_MW)
        t->mw = g->mw;
    if (g->set & GC_EX)
        t->ex_off = g->ex_off;
}
static __attribute__((noinline)) void glane_tick(track_t *t)   /* (kept out of the ISR's loop over the tracks) */
{
    uint32_t tr = trk_index(t), cur, sub, s, ch;
    if (song.g[G_ROUTE] != ROUTE_MPE)
        return;
    if (!rec_on(t)) {                               /* (between takes: what the controls are now, nothing moved) */
        glane_cc_touch[tr] = 0;
        glane_cc_last[tr][0] = t->at;
        glane_cc_last[tr][1] = t->mw;
        glane_cc_last[tr][2] = t->ex_off;
        if (!glane_any[tr])
            return;                                 /* (nothing to play) */
    }
    cur = step_samples(t, div_samples((uint32_t)t->p[P_SDIV]), t->seq_idx) / GL_SUB;
    sub = cur ? t->seq_pos / cur : 0u;
    s = (t->seq_idx % NSTEP) * GL_SUB + (sub < GL_SUB ? sub : GL_SUB - 1u);
    if (glane_slot[tr] == s + 1u)
        return;
    glane_slot[tr] = (uint16_t)(s + 1u);
    glane_cc_tick(t, tr, s);
    if (rec_on(t)) {
        ch = glane_fing[tr] - 1u;
        if (glane_fing[tr] && midi_ch[ch].owned[tr]) {    /* the finger is down: its expression */
            const midi_channel_t *c = &midi_ch[ch];
            glane_t *g = &glane[tr][s];
            g->bend = (int16_t)(c->bend + GL_OFS);
            g->at = c->at;
            g->cc74 = c->cc74;
            g->lift = 0;
            glane_rng[tr][0] = c->rpn;
            glane_rng[tr][1] = c->semis;
            glane_rng[tr][2] = c->cents;
            glane_any[tr] = 1;
            glane_gen++;
            return;
        }
        if (glane_fing[tr]) {                       /* the finger let go: its LIFT, once */
            const midi_channel_t *c = &midi_ch[ch];
            glane_t *g = &glane[tr][s];
            g->bend = (int16_t)(c->bend + GL_OFS);
            g->at = 0;
            g->cc74 = c->cc74;
            g->lift = c->lift;
            glane_fing[tr] = 0;
            glane_any[tr] = 1;
            glane_gen++;
            return;
        }
        if (rec_mode == RM_REPLACE)
            glane[tr][s].bend = GL_EMPTY;
    }
    if (glane_any[tr] && glane[tr][s].bend != GL_EMPTY)
        glane_apply(tr, &glane[tr][s]);
}

#else
/* ARBI MPE 1 (FELUCCA_ROLL, the default): the piano roll (roll.c) records the gestures with each note; the lanes are
 * not built (their RAM and flash are the roll's). The newest finger of a part is still followed (ui_gest.c's dot, the
 * roll's GESTURE mode) */
static uint8_t glane_any[NTRK];                     /* (always 0) */
static uint8_t glane_fing[NTRK];                    /* the finger's channel + 1 (0: none) */
static void glane_clear(uint32_t tr) { (void)tr; }
static void glane_finger(const track_t *t, uint32_t mch)
{
    glane_fing[trk_index(t)] = (uint8_t)(mch < 16u ? mch + 1u : 0u);
}
static uint32_t glane_mch(const track_t *t) { (void)t; return VOICE_MCH_NONE; }
static void glane_tick(track_t *t) { (void)t; }
#endif
