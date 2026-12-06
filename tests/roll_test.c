/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the piano roll (firmware/src/roll.c, ui_roll.c) end to end through the real MIDI queue, sequencer, voices
 * and UI: a Seaboard finger recorded with its gestures, played back on its own channel as it was played, a long note's
 * samples halving, OVERDUB / REPLACE / GESTURE, QUANT, the loop, keys as plain notes, MPE OFF silent, the edits, and
 * SAVE / REVERT (the RAM copy of a FELUCCA_FLASH=0 build; the flash copies: persistence_test.c) */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

static void q(uint32_t st, uint32_t d1, uint32_t d2)
{
    midi_enqueue((st >> 4) | st << 8 | d1 << 16 | d2 << 24, 1);
    events_block(CTL);
}
static uint32_t tick_blocks(uint32_t ticks) { return (div_samples(2) / ROLL_TPS * ticks + CTL - 1u) / CTL; }
static void run_ticks(uint32_t ticks) { blocks(tick_blocks(ticks)); }
static voice_t *voice_on(track_t *t, uint32_t note)
{
    uint32_t i;
    for (i = 0; i < NVOICE; i++)
        if (t->v[i].active && t->v[i].gate && t->v[i].note == note)
            return &t->v[i];
    return NULL;
}
static void reset(void)
{
    ui_power_on();
    memset(midi_notes, 0, sizeof midi_notes);
    fm1_in.notes = kb_prev = 0;
    song.g[G_ROUTE] = ROUTE_MPE;
    song.sel = 0;
    trk[0].p[P_VOICE] = V_POLY;
    trk[0].p[P_AMODE] = 0;
    cin_bars = 0;
    roll_ready();
    events_block(CTL);
}
static void play(int rec)
{
    song.rec = rec ? 1u : 0u;
    seq_start();
    events_block(CTL);
}
static void stop(void)
{
    seq_stop();
    events_block(CTL);
    song.rec = 0;
}
static int near(int32_t a, int32_t b, int32_t d) { return a - b <= d && b - a <= d; }

static int record_test(void)
{
    int bad = 0, ok;
    uint32_t k;
    roll_note_t *r;
    voice_t *v;
    reset();
    play(1);
    q(0x92, 60, 100);                                  /* a finger on channel 3 */
    for (k = 0; k < 16u; k++) {                        /* 2 steps: pressed harder, slid up, bent up */
        q(0xD2, 8u * k, 0);
        q(0xB2, 74, 40u + 4u * k);
        q(0xE2, 0, 64u + k);
        run_ticks(1);
    }
    q(0x82, 60, 50);                                   /* let go, LIFT 50 */
    r = &roll.note[0];
    ok = roll.h.n == 1u && r->note == 60u && r->strike && r->lift == 50u && !(r->flags & RF_PLAIN) && r->start <= 1u &&
         near(r->len, 16, 2);
    ok &= r->press[0] < 16u && r->press[15] >= 100u && r->slide[1] <= 48u && r->slide[15] >= 90u && r->bend[0] < 300 &&
          r->bend[15] > 1500;
    for (k = 1; k < ROLL_PTS; k++)
        ok &= r->press[k] >= r->press[k - 1u];
    bad += check("roll: a Seaboard finger recorded: its note, STRIKE, LIFT, 16 points of PRESS SLIDE GLIDE", ok);
    ok = 1;
    for (k = 0; k < 64u; k++)
        ok &= !step_on(&trk[0].step[k]) || trk[0].step[k].note[0] != 60u;
    bad += check("roll: MPE mode records into the roll, not into the steps", ok);
    stop();

    play(0);                                           /* played back: on a roll channel, as it was played */
    v = voice_on(&trk[0], 60);
    ok = v && v->mch >= MCH_ROLL && v->mch < MCH_END && v->vel == r->strike;
    run_ticks(8);
    if (v) {
        const midi_channel_t *c = &midi_ch[v->mch];
        ok &= near(c->at, r->press[7], 12) && near(c->cc74, r->slide[7], 6) && c->bend > 600;
    }
    run_ticks(12);
    ok &= !voice_on(&trk[0], 60) && v && midi_ch[v->mch].lift == 50u;
    bad += check("roll: played back on its own channel, the points as played, ended with its LIFT", ok);
    stop();

    song.g[G_ROUTE] = 0;                                /* MPE OFF: the roll is silent */
    play(0);
    run_ticks(2);
    ok = !voice_on(&trk[0], 60);
    stop();
    song.g[G_ROUTE] = ROUTE_MPE;
    bad += check("roll: MPE OFF: the roll does not play", ok);
    return bad;
}

static int long_note_test(void)
{
    int bad = 0, ok = 1;
    uint32_t k;
    roll_note_t *r;
    reset();
    play(1);
    q(0x93, 64, 90);
    for (k = 0; k < 40u; k++) {                        /* 40 steps (320 ticks): the pressure 0 -> 117 */
        q(0xD3, k * 3u, 0);
        run_ticks(8);
    }
    q(0x83, 64, 64);
    r = &roll.note[0];
    ok = roll.h.n == 1u && near(r->len, 320, 3) && r->press[0] <= 6u && r->press[15] >= 105u && near(r->press[8], 63, 10);
    for (k = 1; k < ROLL_PTS; k++)
        ok &= r->press[k] >= r->press[k - 1u];
    bad += check("roll: a long note (40 steps): its samples halve, its 16 points still follow the gesture", ok);
    stop();
    return bad;
}

static int modes_test(void)
{
    int bad = 0, ok;
    uint32_t k, before;
    reset();
    play(1);
    q(0x92, 60, 100);                                  /* a note at the top */
    run_ticks(8);
    q(0x82, 60, 64);
    run_ticks(8);
    q(0x92, 62, 100);                                  /* one at step 3 */
    run_ticks(8);
    q(0x82, 62, 64);
    stop();
    ok = roll.h.n == 2u;
    roll.h.mode = RL_OVERDUB;
    play(1);
    run_ticks(4);
    q(0x94, 67, 80);
    run_ticks(4);
    q(0x84, 67, 64);
    stop();
    ok &= roll.h.n == 3u;
    bad += check("roll: OVERDUB keeps the take and adds the new notes", ok);

    roll.h.mode = RL_REPLACE;                           /* REPLACE: passed notes go, this pass's notes stay */
    play(1);
    run_ticks(20);
    q(0x95, 72, 80);
    run_ticks(4);
    q(0x85, 72, 64);
    stop();
    ok = roll.h.n == 1u && roll.note[0].note == 72u;
    bad += check("roll: REPLACE removes what the play position passes, keeps this pass's", ok);

    roll.h.mode = RL_GESTURE;                           /* GESTURE: the finger's pressure into the note playing */
    roll.note[0].start = 0;
    roll.note[0].len = 32;
    memset(roll.note[0].press, 10, ROLL_PTS);
    before = roll.h.n;
    play(1);
    q(0x96, 50, 100);                                  /* (a finger anywhere: its expression) */
    q(0xD6, 120, 0);
    run_ticks(30);
    q(0x86, 50, 64);
    stop();
    ok = roll.h.n == before;
    for (k = 1; k < 14u; k++)
        ok &= roll.note[0].press[k] == 120u;
    bad += check("roll: GESTURE writes the finger's PRESS into the notes playing, adds none", ok);

    reset();                                           /* QUANT 1/16: the start on the grid */
    roll.h.quant = RQ_16;
    play(1);
    run_ticks(5);                                      /* (tick 5: the nearer 1/16 is step 2) */
    q(0x92, 60, 100);
    run_ticks(4);
    q(0x82, 60, 64);
    stop();
    ok = roll.h.n == 1u && roll.note[0].start == ROLL_TPS;
    bad += check("roll: QUANT 1/16 moves a recorded start onto the 1/16 grid", ok);

    reset();                                           /* the loop: LENGTH 1 bar; a note held over its end ends there */
    roll.h.steps = 16;
    play(1);
    run_ticks(120);
    q(0x92, 60, 100);
    run_ticks(20);
    ok = roll.h.n == 1u && roll.note[0].start + roll.note[0].len == 128u && !(roll.note[0].flags & RF_NEW);
    q(0x82, 60, 64);
    ok &= roll.h.n == 1u;
    stop();
    bad += check("roll: the take loops at its LENGTH; a note held over the end ends there", ok);

    reset();                                           /* the FM-1's keys: plain notes, played without a channel */
    play(1);
    input_on(&trk[0], 65, 90);
    run_ticks(4);
    input_off(&trk[0], 65);
    stop();
    ok = roll.h.n == 1u && (roll.note[0].flags & RF_PLAIN) && roll.note[0].note == 65u;
    play(0);
    ok &= voice_on(&trk[0], 65) && voice_on(&trk[0], 65)->mch == VOICE_MCH_NONE;
    stop();
    bad += check("roll: a key recorded into the roll plays as a key (no channel)", ok);
    return bad;
}

static int edit_test(void)
{
    int bad = 0, ok;
    reset();
    play(1);
    q(0x92, 60, 100);
    q(0xD2, 80, 0);
    run_ticks(5);
    q(0x82, 60, 64);
    run_ticks(6);
    q(0x92, 64, 100);
    q(0xD2, 40, 0);
    run_ticks(5);
    q(0x82, 64, 64);
    stop();
    ok = roll.h.n == 2u;
    roll_quantize(1);
    ok &= roll.note[1].start % ROLL_TPS == 0u;
    roll_scale(0, 0, 40);
    ok &= roll_peak(0, 0) == 40u;
    play(0);
    roll_del(0);                                       /* (deleted while it sounds: it ends) */
    events_block(CTL);
    ok &= roll.h.n == 1u && !voice_on(&trk[0], 60);
    stop();
    bad += check("roll: QUANTIZE a note, scale its PRESS to a peak, delete it while it sounds", ok);

    ok = roll_save() == 0 && !roll_rs.dirty;                /* SAVE, a change, REVERT: the saved take back */
    roll_clear();
    ok &= roll.h.n == 0u && roll_rs.dirty;
    ok &= roll_load() == 0 && roll.h.n == 1u && roll.note[0].note == 64u && !roll_rs.dirty;
    play(0);
    ok &= roll_save() == 1;                            /* (refused while playing) */
    stop();
    bad += check("roll: SAVE, then REVERT brings the saved take back; no SAVE while playing", ok);
    {                                                  /* a glide connector stays joined through QUANTIZE */
        uint32_t k, sm = roll_semis();
        roll_clear();
        roll.h.quant = 2;                                  /* (1/16) */
        roll.note[0] = (roll_note_t){0};
        roll.note[0].start = 3; roll.note[0].len = 30; roll.note[0].note = 60; roll.note[0].strike = 90;
        for (k = 0; k < ROLL_PTS; k++)
            roll.note[0].bend[k] = (int16_t)(k < 12u ? 0 : (int32_t)(k - 11u) * 5 * 8192 / (int32_t)sm / 4);
        roll.note[1] = roll.note[0];
        roll.note[1].start = 33; roll.note[1].len = 20; roll.note[1].note = 65;
        for (k = 0; k < ROLL_PTS; k++)
            roll.note[1].bend[k] = 0;
        roll.h.n = 2;
        ok = roll_joined(&roll.note[0], &roll.note[1]) && !roll_joined(&roll.note[1], &roll.note[0]);
        roll_quantize(1);                                  /* 33 -> 32: the first now ends at 32 */
        ok &= roll.note[1].start == 32u && roll.note[0].start + roll.note[0].len == 32u && roll_joined(&roll.note[0], &roll.note[1]);
        roll_quantize(0);                                  /* 3 -> 0: it keeps ending at 32 */
        ok &= roll.note[0].start == 0u && roll.note[0].len == 32u && roll_joined(&roll.note[0], &roll.note[1]);
        bad += check("roll: QUANTIZE keeps a glide connector joined (the note gliding in ends where the next now starts)", ok);
    }

    return bad;
}

/* the FM-1's pages: SEQ opens ROLL in MPE mode; KNOB 3 picks, OCT- deletes, EDIT opens NOTE, its knobs and SHAPE;
 * TAKE's LENGTH, OCT+ saves; SAVE on the roll saves the take; MPE OFF: SEQ opens the step pages */
static int pages_test(void)
{
    int bad = 0, ok;
    uint32_t k;
    reset();
    for (k = 0; k < 3u; k++) {                         /* three notes: bar 1 (E4), step 5 (C4), step 9 (G4) */
        roll_note_t *r = &roll.note[k];
        memset(r, 0, sizeof *r);
        r->note = (uint8_t)(k == 0u ? 64u : k == 1u ? 60u : 67u);
        r->start = (uint16_t)(k * 4u * ROLL_TPS);
        r->len = 2u * ROLL_TPS;
        r->strike = 90;
        r->lift = 64;
        memset(r->press, 100, ROLL_PTS);
        memset(r->slide, 64, ROLL_PTS);
    }
    roll.h.n = 3;
    go_home();
    press(B_SEQ);
    frames(100);
    ok = !ui.home && cur_page()->graph == GR_PROLL;
    turn(EN_K3, 1);
    ok &= ur.sel == 0;
    turn(EN_K3, 1);
    ok &= ur.sel == 1 && roll.note[ur.sel].note == 60u;
    press(B_OCTDN);                                    /* DELETE */
    ok &= roll.h.n == 2u && ur.sel < 0 && roll.note[0].note != 60u && roll.note[1].note != 60u && roll_rs.dirty;
    bad += check("roll pages: SEQ opens ROLL in MPE mode; KNOB 3 picks in time order; OCT- deletes the note", ok);

    turn(EN_K3, 2);                                    /* the last one, G4 */
    ok = ur_ok() && roll.note[ur.sel].note == 67u;
    press(B_EDIT);
    frames(50);
    ok &= cur_page()->graph == GR_PNOTE;
    turn(EN_K1, 2);
    ok &= roll.note[ur.sel].note == 69u;
    turn(EN_K4, -10);
    ok &= roll.note[ur.sel].strike == 80u;
    press(B_EDIT);                                     /* SHAPE */
    frames(50);
    ok &= ur.shape == 1u;
    turn(EN_K2, -50);
    ok &= roll_peak((uint32_t)ur.sel, 0) == 50u && roll.note[ur.sel].press[3] == 50u;
    bad += check("roll pages: EDIT opens NOTE (PITCH, STRIKE); EDIT again its SHAPE: PRESS scaled to a peak", ok);

    go_page(GR_PTAKE);
    turn(EN_K1, 1);
    ok = roll.h.steps == ROLL_STEPS_DEF + 16u;
    turn(EN_K2, 2);
    ok &= roll.h.quant == RQ_16;
    press(B_OCTUP);                                    /* SAVE */
    ok &= !roll_rs.dirty && roll_rs.saved;
    roll.h.n = 0;
    press(B_OCTDN);                                    /* REVERT */
    ok &= roll.h.n == 2u && roll.h.steps == ROLL_STEPS_DEF + 16u;
    go_page(GR_PROLL);
    turn(EN_K1, 1);
    roll_touch();
    press(B_SAVE);
    frames(50);
    ok &= !roll_rs.dirty && !ui.home && cur_page()->graph == GR_PROLL;
    bad += check("roll pages: TAKE's LENGTH and QUANT, OCT+ saves, OCT- reverts; SAVE on ROLL saves the take", ok);

    {                                                  /* REC held in MPE mode: the take AND the track's steps cleared */
        track_t *t = &trk[song.sel % NPART];
        roll.h.n = 2;
        t->step[3].n = 1;
        t->step[3].hit = 1;
        hold(B_REC);
        frames(10);
        ok = roll.h.n == 0u && seq_is_empty(t) && msg_is("TRACK CLEARED");
        bad += check("REC held, MPE ON: the take and the selected track's steps cleared (TRACK CLEARED)", ok);
    }

    {                                                  /* MPE ON: SEQ again goes on to the 4 x 64 steps' pages */
        uint32_t seen = 0;
        go_home();
        for (k = 0; k < 10u; k++) {
            press(B_SEQ);
            frames(600);
            seen |= cur_page()->graph == GR_ROLL ? 1u : cur_page()->graph == GR_SEQTRK ? 2u : cur_page()->graph == GR_GRID64 ? 4u : 0u;
        }
        bad += check("roll pages: MPE ON: SEQ reaches STEP, TRACKS and GRID too (the steps kept)", seen == 7u);
    }
    song.g[G_ROUTE] = 0;                               /* MPE OFF: the step sequencer's pages */
    go_home();
    press(B_SEQ);
    frames(100);
    ok = !ui.home && cur_page()->fam == FAM_SEQ && !roll_page_g(cur_page()->graph);
    song.g[G_ROUTE] = ROUTE_MPE;
    bad += check("roll pages: MPE OFF: SEQ opens the 4 x 64 step pages, not the roll", ok);
    return bad;
}

int main(void)
{
    int bad = record_test() + long_note_test() + modes_test() + edit_test() + pages_test();
    printf("%s\n", bad ? "ROLL TEST FAILED" : "roll tests passed");
    return bad != 0;
}
