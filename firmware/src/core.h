/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* FELUCCA core types: tracks, voices, engines, parameters.
 * Four tracks, each a synth part: its own engine, preset, parameters, voices and 64-step
 * pattern. The parts share one budget of NVOICE sounding voices (voice.c). Drums are the DRUM
 * engine (General MIDI map) on any part; the SAMPLE engine's PERC set is retired (drum_from_perc).
 * Sections: sizes, parameters, voices and engines, tracks and the song, system. */
#include <stdint.h>

/* ------------------------------------------------------------ sizes --- */
#ifndef NVOICE
#define NVOICE 8                 /* voices per part, and the budget shared by all parts. -DNVOICE=12/16 raises it:
                                  * step 7, the voices render across the two cores (Clipper's build option) */
#endif
#define NPART 4                  /* synth parts: tracks 1..4 */
#define NTRK NPART               /* tracks (the formats and the protocol count these): every track is a part */
#define NSTEP 64
#define HALF_FRAMES 128          /* I2S half buffer: 2.9 ms at 44.1 kHz (a key waits 0..1 half, then plays 1 half later) */
#ifndef FELUCCA_SLICE
#define FELUCCA_SLICE 0          /* the SLICE engine (eng_slice.c), engine 13. ARBI MPE 1: off by default (flash room for M1,
                                  * the gesture DEPTH and the Equator2-style sounds); FELUCCA_SLICE=1 builds it again */
#endif
#ifndef FELUCCA_FM4
#define FELUCCA_FM4 0            /* the DIGITAL engine (eng_digital.c, four-operator FM): kept in the tree, not built
                                  * by default; replaced by FM6, its sounds convert (fm4_convert.c) */
#endif
#ifndef FELUCCA_ROLL
#define FELUCCA_ROLL 1           /* ARBI MPE 1: SEQ in MPE mode is the one-track piano roll (roll.c), every note with its
                                  * own gestures; it takes the per-track gesture lanes' RAM and flash (gest_lane.c,
                                  * gest_store.c: built only with FELUCCA_ROLL=0) */
#endif
#ifndef FELUCCA_M1
#define FELUCCA_M1 1             /* the M1 oscillator scaffold: stable ID 14; 0 keeps the ID reserved/unavailable */
#endif
#ifndef FELUCCA_CPU2
#define FELUCCA_CPU2 1           /* the second core (src/felucca.c): 1 = built in, MENU > 2ND CORE ON lets it render
                                  * some parts; 0 = none of it */
#endif
#define C1_NP (FELUCCA_CPU2 ? NPART : 1)   /* the copies of the state a part's render writes that parts shared before the
                                            * second core (mod.c, voice.c SPREAD, eng_formant.c): one each with two cores,
                                            * one for all with one, as up to 1.6 */
#define C1_PI(t) ((uint32_t)((t) - trk) % C1_NP)   /* a part's copy */
#define ENGI_DIGITAL 1u          /* reserved without FELUCCA_FM4: never selectable (eng_ok), its sounds load as FM6 */
#define ENGI_SLICE 13u           /* SLICE: storage ID 13 always; compiled only when FELUCCA_SLICE=1 */
#define ENGI_M1 14u              /* M1 oscillator: storage ID 14 permanently reserved (Phase 1 LOCKED D1/D2) */
#define NENGINES 15u             /* stable storage IDs 0..14; 13/14 may be known-unavailable in some builds */
#define NENG_SHOWN (NENGINES - !FELUCCA_FM4 - !FELUCCA_SLICE - !FELUCCA_M1)   /* selectable engines: PRESETS, EDIT layer, editor,
                                                * in the display order of engines.c ENGINE_ORDER */
#define UP_SLOTS 32u             /* user presets (upreset.c) */

/* ------------------------------------------------------- parameters --- */
/* the engine interface (Felucca-Engines, MIT: engines/, a git submodule): param_desc_t and F_*, voice_t,
 * vmod_t, preset_t with FX() / PAT(), engine_t, NELEM */
#include "../engines/src/felucca_engine.h"

enum {                          /* per-track parameters */
    P_LEVEL,
    P_ATK, P_DEC, P_SUS, P_REL,
    P_ED_FLT, P_ED_PIT, P_ED_SHP, P_ED_FX,     /* P_ED_FX: unused, kept for the formats / protocol */
    P_LRATE, P_LWAVE, P_LPHASE, P_LFADE,
    P_LD_PIT, P_LD_FLT, P_LD_SHP, P_LD_AMP,
    P_AMODE, P_ARATE, P_AOCT, P_AGATE,
    P_ASWING, P_APROB, P_AHOLD, P_AORDER,
    P_ROOT, P_SCALE, P_QUANT, P_TRANS,
    P_SLEN, P_SDIV, P_SSWING, P_SGATE,
    P_DIST, P_CHOR, P_DLY, P_REV,
    P_VOICE, P_GLIDE, P_PAN, P_MUTE,
    P_GLMODE, P_PRIO, P_ALLOC, P_DETUNE,
    P_SLCR, P_SLPAT, P_SLRATE, P_SLDEPTH,      /* SLICER insert (slicer.c) */
    P_M1SRC, P_M1DST, P_M1AMT,                 /* modulation matrix (mod.c): 4 slots of SRC, DST, AMT; */
    P_M2SRC, P_M2DST, P_M2AMT,                 /* new common parameters go just before P_E0 (user presets */
    P_M3SRC, P_M3DST, P_M3AMT,                 /* and projects map by count) */
    P_M4SRC, P_M4DST, P_M4AMT,
    P_FM1_ATK, P_FM1_DEC, P_FM1_SUS, P_FM1_REL, P_FM1_LEVEL,
    P_FM2_ATK, P_FM2_DEC, P_FM2_SUS, P_FM2_REL, P_FM2_LEVEL,
    P_FM3_ATK, P_FM3_DEC, P_FM3_SUS, P_FM3_REL, P_FM3_LEVEL,
    P_FM4_ATK, P_FM4_DEC, P_FM4_SUS, P_FM4_REL, P_FM4_LEVEL,
    P_CHRD, P_VOIC,                            /* chord keys (chord.c): one key plays a chord; its voicing */
    P_LN0, P_LN1, P_LN2, P_LN3, P_LN4, P_LN5, P_LN6, P_LN7,   /* DRUM lane levels (eng_drum.c, #97): KICK .. BELL */
    P_LSYNC, P_LTRIG, P_LPOL,                  /* 1.2 (#154): LFO SYNC (OFF, a note value), TRIG (NOTE, FREE), POL (BI, UNI) */
    P_SQNT,                                    /* 1.2 (#162): QUANTIZE, the steps' recorded / nudged timing (ON: none) */
    P_SPRD,                                    /* (#148): SPREAD, the voices of a POLY / UNISON track around PAN (fx.c) */
    P_ITYPE, P_IA, P_IB, P_IC, P_IMIX,         /* 1.5 (#78, #177): the INSERT, its TYPE, three values and MIX (fx.c) */
    P_FTYPE,                                   /* 1.5 (#104): ANALOG's filter TYPE, LP (as before) / BP / HP (eng_analog.c) */
    P_ESYNC,                                   /* 1.5 (#175): ENV SYNC: ATK DEC REL as note values of the tempo (voice.c) */
    P_E0, P_E1, P_E2, P_E3, P_E4, P_E5, P_E6, P_E7,
    P_COUNT
};
/* ARBI MPE 1: M1's OSC 3 (engines.c m1_render, EDIT > OSC 3) keeps its four values in track values only DIGITAL's
 * operators used (retired, FELUCCA_FM4; a track is one engine at a time): no new parameter, so P_COUNT and every
 * stored format (projects: FUN10 has no spare byte left; user presets; the sound store; the editor protocol) stay
 * as they are. Each slot's TP default (0) is OSC 3's: LEVEL 0 = off (every M1 sound of before), WAVE SAW, TUNE and
 * FINE 0. M1's own descriptors (params.c M1_O3_DESC: track_desc, param_desc_of) give their names and ranges */
#define P_O3LVL P_FM1_ATK
#define P_O3WAV P_FM1_DEC
#define P_O3TUN P_FM1_REL
#define P_O3FIN P_FM2_ATK

enum {                          /* global parameters */
    G_BPM, G_SWING, G_CLOCK, G_TUNE,
    G_DTIME, G_DFDBK, G_DCOLOR, G_DMIX,
    G_RSIZE, G_RDAMP, G_CRATE, G_CDEPTH,
    G_MIDI, G_SYNC, G_ROUTE, G_INFO,   /* G_ROUTE: MIDI IN, 0 CH1-4 (channels 1..4 -> parts 1..4, 5..16 ignored), 1 SEL;
                                        * 1.2: 2..4 CH5-8 CH9-12 CH13-16 (seq.c midi_base); 1.5.5: 5 TRACK (song.mch);
                                        * MPE: 6 (step 2, seq.c mpe_base: one part, one voice per member channel) */
    G_SLOT, G_NAME, G_LOAD, G_SAVE,
    G_ENGSEL, G_ENGGO,          /* no page: the editor switches the engine with a SET of G_ENGSEL; G_ENGGO is
                                 * unused (ids are fixed by the formats and the protocol) */
    G_CLRSEQ, G_INITSND,
    G_RTYPE,                    /* REVERB TYPE: 0 ROOM, 1 SPRING, 2 HALL (1.2, the power-on default) (fx.c). Was
                                 * G_DRCH, the GM drum part's MIDI channel (inert since 1.0, never read); projects
                                 * of formats before FUN7 load it as ROOM (project.c proj_rtype_room) */
    G_DRLVL, G_DRREV,           /* inert (label "-", on no page): the GM drum part they set is gone; kept
                                 * because the ids and G_COUNT are fixed by the formats and the protocol (only
                                 * the import of an old project reads them: proj_drums_to_part) */
    G_COUNT
};

/* stored parameters of an older layout -> today's P_* order. A store keeps np = the P_COUNT it was
 * written with; common parameters are only ever added just before P_E0, so the first np - 8 are
 * P_LEVEL.. in order and the last 8 are P_E0..P_E7; the parameters a store does not have take def[]
 * (user presets, projects of formats 1 and 2) */
static void params_by_count(int16_t *out, const int16_t *in, uint32_t np, const int16_t *def)
{
    uint32_t i, nc = np - 8u;
    for (i = 0; i < P_E0; i++)
        out[i] = i < nc ? in[i] : def[i];
    for (i = 0; i < 8u; i++)
        out[P_E0 + i] = in[nc + i];
}

/* engine indices the stores name (engines.c ENGINES[]: append-only) */
#define ENGI_PHYS 9u
#define ENGI_DRUM 10u
/* PHYS MODEL DRUM (MODEL 4, before 1.0) -> the DRUM engine, its E values in place: {MODEL, TUNE, TONE, DECY,
 * SNAP, ACC, KICK 0..127, PERC 0..127} -> {KIT, TUNE, TONE, DECY, SNAP, ACC, KICK 0..1, DRV 0}. 1 = it was one
 * (its engine is ENGI_DRUM now); projects (project.c) and user presets (upreset.c) */
static int drum_from_phys(uint32_t engine, int16_t *e)
{
    if (engine != ENGI_PHYS || e[0] != 4)
        return 0;
    e[0] = (int16_t)((e[7] < 0 ? 0 : e[7] > 127 ? 127 : e[7]) >> 5);   /* PERC -> KIT: STD HAND CYM H+CYM */
    e[6] = (int16_t)(e[6] >= 64);                                       /* KICK: PUNCH, ROUND */
    e[7] = 0;
    return 1;
}

/* SAMPLE SET 4 was PERC, the GM-mapped drum kit (tools/gen_samples.py); retired after 1.0.2: its index stays
 * (SET / GRAIN SRC 4 is an alias of PIANO, USR1..3 keep 5..7). A sound that selected it is the DRUM engine with
 * its default kit (eng_drum.c DRUM_PRESETS[0]: the same GM key map, so its patterns still play as drums): its E
 * values become the kit's, the rest of the sound (mix, sends, matrix, ..) stays. 1 = it was one (its engine is
 * ENGI_DRUM now); projects (project.c proj_perc), user presets (upreset.c up_migrate), factory preset 4 and
 * favourites (ui.c, settings_persist.c). Idempotent */
#define ENGI_SAMPLE 4u
#define SMP_SET_PERC 4u
#define DRUM_KIT_E {0, 64, 70, 64, 64, 100, 0, 0}   /* {KIT STD, TUNE, TONE, DECY, SNAP, ACC, KICK PUNCH, DRV} */
static int drum_from_perc(uint32_t engine, int16_t *e)
{
    static const int16_t KIT[8] = DRUM_KIT_E;
    uint32_t i;
    if (engine != ENGI_SAMPLE || e[0] != (int16_t)SMP_SET_PERC)
        return 0;
    for (i = 0; i < 8u; i++)
        e[i] = KIT[i];
    return 1;
}

/* ------------------------------------------------- voices, engines --- */
enum { V_POLY, V_MONO, V_LEGATO, V_UNISON };   /* P_VOICE */
/* voice_t, vmod_t, preset_t, engine_t: felucca_engine.h (above) */

/* ------------------------------------------------- tracks, the song --- */
enum { ST_NOTE, ST_TIE, ST_REST };
#define SF_ACCENT 1u
#define SF_SLIDE 2u
#define SF_RATCH_SH 3u                   /* RATCH: the hits of a NOTE step - 1 (0..3: x1..x4, seq.c seq_ratchet); */
#define SF_RATCH (3u << SF_RATCH_SH)     /* bits 3..4, so a user preset's pattern (flag 4 = tie) carries it too */
#define NLANE 8                  /* drum lanes of a step (the DRUM engine's: eng_drum.c DRUM_LANE_NOTE) */
typedef struct {                 /* acid-style step: up to 4 notes (POLY), time, accent, slide; drum hits */
    uint8_t note[4];
    uint8_t n;                   /* notes in use, 0 = empty */
    uint8_t time;                /* ST_NOTE / ST_TIE / ST_REST */
    uint8_t flags;               /* SF_ACCENT | SF_SLIDE | SF_RATCH */
    uint8_t vel;
    uint8_t hit;                 /* bit l: lane l hits (its GM note, on any engine): the DRUM grid */
    uint8_t acc;                 /* bit l: that hit is accented (velocity 127) */
    uint8_t probability;         /* 0 = legacy 100%; 1..100 = percent, 101 = silent; 1.5.5: 102..112 a condition */
} step_t;
typedef struct {                 /* a step as formats 1..4 (projects to FUN4) stored it: no hits */
    uint8_t note[4];
    uint8_t n, time, flags, vel;
} step8_t;

/* Probability keeps zero-initialized and legacy patterns at 100%. */
/* 1.5.5 (#209): CONDITIONS, in the chance byte's free values (no format change): COND_FIRST + c - 1 is condition c
 * (1..NCOND): a:b (1:2 2:2 1:3 2:3 3:3 1:4 2:4 3:4 4:4) plays on loop a of every b of its track (seq.c seq_cond), FILL
 * while FILL is held (GLO + E4), !FILL while not. A step has a chance or a condition (one byte): a condition plays at
 * 100 %. Firmware before 1.5.5 refuses a project holding one (its proj_unpack wants 0..101): the slot reads empty there.
 * The knobs and the lists show the two as one value (step_chance_v): 0..100 %, then 101..100 + NCOND the conditions */
#define COND_FIRST 102u
#define NCOND 11u
#define COND_FILL 10u                    /* FILL, NOT FILL: the last two */
#define COND_NFILL 11u
#define CHANCE_V_MAX (100u + NCOND)
static uint32_t step_cond(const step_t *s)   /* its condition 1..NCOND, 0 none */
{
    return s->probability >= COND_FIRST && s->probability < COND_FIRST + NCOND ? s->probability - COND_FIRST + 1u : 0u;
}
static uint32_t step_chance(const step_t *s)
{
    return !s->probability ? 100u : s->probability <= 100u ? s->probability : s->probability == 101u ? 0u : 100u;
}
static void step_set_chance(step_t *s, uint32_t chance) { s->probability = (uint8_t)(chance >= 100u ? 0u : chance ? chance : 101u); }
static uint32_t step_chance_v(const step_t *s) { uint32_t c = step_cond(s); return c ? 100u + c : step_chance(s); }
static void step_set_chance_v(step_t *s, uint32_t v)
{
    if (v > 100u)
        s->probability = (uint8_t)(COND_FIRST - 101u + (v < CHANCE_V_MAX ? v : CHANCE_V_MAX));
    else
        step_set_chance(s, v);
}
/* RATCH: a NOTE step plays its notes and hits this many times (1..4), in equal parts of the step; every older
 * pattern holds 0 there, x1 */
static uint32_t step_ratchet(const step_t *s) { return ((s->flags & SF_RATCH) >> SF_RATCH_SH) + 1u; }
static void step_set_ratchet(step_t *s, uint32_t hits)
{
    s->flags = (uint8_t)((s->flags & ~SF_RATCH) | ((hits < 1u ? 0u : hits > 4u ? 3u : hits - 1u) << SF_RATCH_SH));
}
/* NUDGE (1.2, #162, D98): a step's timing, in 1/NUDGE_DIV of the track's DIV, -8..+7 (half a step early .. 7/16 late);
 * live recording keeps it, SEQ > AUTOMATION's NUDGE rows and STEP (steps held + PRESETS) set it, the track's QUANTIZE
 * OFF (P_SQNT, AUTOMATION's QUANTIZE row) plays it (seq.c seq_tick).
 * Four bits of the flags no other field uses: 4 (bit 3 of the nudge, its sign) and 32 64 128 (bits 0..2). 0 = on the
 * step: every older pattern. A user preset's pattern keeps none (upreset.c up_pat_norm) */
#define NUDGE_DIV 16
#define SF_NUDGE (4u | 0xE0u)
static int32_t step_nudge(const step_t *s)
{
    uint32_t u = (uint32_t)(s->flags >> 5) | (uint32_t)(s->flags & 4u) << 1;
    return (int32_t)(u ^ 8u) - 8;
}
static void step_set_nudge(step_t *s, int32_t v)
{
    uint32_t u = (uint32_t)(v < -8 ? -8 : v > 7 ? 7 : v) & 15u;
    s->flags = (uint8_t)((s->flags & ~SF_NUDGE) | (u & 7u) << 5 | (u >> 1 & 4u));
}
#define MOTION_MAX 128u          /* 1.2 (FUN10): 64 before */
/* Four tracks x64 steps fit one byte. Values retain their signed parameter range (-64..127: an int8_t, 1.2).
 * param: the P_* id (< 128: P_COUNT is at most 127, project.c), bit 7 (MOTION_LOCK, 1.1) a parameter lock: the value
 * sounds on that step only and goes back after it (motion.c motion_step); without it an automation event, the
 * value holds until another one changes it. One record per (track, step, id), of either kind */
#define MOTION_LOCK 0x80u
#define MOTION_ID(e) ((uint32_t)(e)->param & 0x7Fu)
typedef struct { uint8_t place, param; int8_t value; } motion_event_t;
typedef struct { uint8_t count, on, rsv[2]; motion_event_t event[MOTION_MAX]; } motion_store_t;
_Static_assert(sizeof(motion_store_t) == 388u, "motion disk layout (FUN10)");
#define CHAIN_ROWS 16u
/* A song section (1.2, FUN10): the PROJECT slot each track plays (0..3, A..D; CHAIN_SILENT "-": that track plays
 * nothing there) and its repeats (1..16). Up to 1.1 a row was {slot, repeat}, all four tracks on that slot
 * (chain_v9_t, FUN6..FUN9): it loads as a section with the four on it (song_chain.c chain_from_v9) */
#define CHAIN_SILENT 4u
typedef struct { uint8_t slot[NTRK], repeat; } chain_row_t;
typedef struct {
    uint8_t count, rsv[3];
    chain_row_t row[CHAIN_ROWS];
} chain_config_t;
typedef struct { uint8_t slot, repeat; } chain_row_v9_t;   /* frozen: the rows of FUN6..FUN9 */
typedef struct {
    uint8_t count, rsv[3];
    chain_row_v9_t row[CHAIN_ROWS];
} chain_v9_t;
_Static_assert(sizeof(chain_config_t) == 84u && sizeof(chain_v9_t) == 36u, "song chain layouts (FUN10 / FUN6..FUN9)");

typedef struct track {
    int16_t p[P_COUNT];
    uint8_t engine, preset;      /* engine: what the audio ISR renders */
    uint8_t eng_req;             /* engine the UI asked for (the ISR switches at a block start) */
    uint8_t user;                /* user preset slot + 1 the sound came from (UI), 0 = none */
    voice_t v[NVOICE];
    /* LFO */
    uint32_t lfo_ph;
    int32_t lfo_val;             /* Q15 */
    int32_t lfo_fade;            /* Q15 ramp after note-on */
    uint32_t lfo_rnd;
    int16_t lfo_prev;            /* the S&H value of the cycle before (mod.c SLEW glides from it to lfo_rnd's) */
    /* keyboard / arp input: held notes in press order */
    uint8_t held[16];
    uint8_t nheld;
    uint8_t arp_phys;            /* keys physically held for the arp */
    uint8_t latched;             /* HOLD: keep notes after release */
    /* arp runtime */
    uint32_t arp_pos;            /* q8 samples into the current arp step */
    uint32_t arp_idx;
    uint8_t arp_note;            /* sounding arp note, 0 = none */
    uint8_t arp_walk;            /* WALK: the place in the note list it stands on */
    uint8_t arp_ch[3];           /* CHORD: the other notes sounding with arp_note, 0 = none */
    uint32_t arp_off;            /* q8 sample time of its note-off */
    /* sequencer */
    step_t step[NSTEP];
    uint32_t seq_pos;            /* q8 samples into the current step */
    uint16_t seq_idx;
    uint8_t seq_notes[4 + NLANE];   /* sounding seq notes (the step's notes, then its hits) */
    uint8_t seq_n;
    uint8_t seq_hold;            /* last step slides: keep the notes until the next step */
    uint8_t slide_glide;         /* next legato note glides (slide) */
    uint8_t rat_left;            /* RATCH: repeats of the playing step still to come (seq.c seq_ratchet) */
    uint32_t seq_off;
    uint8_t seq_active;          /* any step programmed */
    uint8_t rskip_idx;           /* live recording put notes into the step about to play: */
    uint8_t rskip_n, rskip[NLANE];   /* do not trigger them again there (they sound already) */
    /* NUDGE (QUANTIZE OFF, seq.c seq_tick): a step plays at its start + its nudge. Latched as a step starts: */
    uint32_t nd_late;            /* the step playing now plays at this seq_pos + 1 (0: it played) */
    uint32_t nd_early;           /* the next step plays early, at this seq_pos + 1 of this one (0: on its start) */
    uint8_t nd_fired;            /* that step + 1 once it played early (its start then plays nothing), 0 = none */
    /* live recording of held notes (seq.c rec_hold): the steps they are held into become TIEs */
    uint8_t rh_n, rh_note[4];    /* recorded notes still held, 0 = none */
    uint8_t rh_start;            /* the step they were recorded into */
    uint8_t rh_ties;             /* TIE steps written after it */
    uint8_t rh_last;             /* the last of them; rh_bak: what it held (an early release puts it back) */
    step_t rh_bak;
    /* mono */
    uint8_t mono_stack[8];
    uint8_t nmono;
    uint8_t mono_note;           /* note the MONO / LEGATO / UNISON voice(s) play, 0 = none */
    uint8_t rr;                  /* POLY ROTATE: next voice to try */
    /* mix runtime */
    int32_t peak;
    int32_t dist_hp, dist_lp1, dist_lp2;   /* DIST insert state (fx.c) */
    uint8_t tail;                /* blocks to mix after the last voice (the DIST / INSERT tail) */
    uint8_t ins_run;             /* the INSERT still sounds (fx.c track_insert: its wet share above 0) */
    uint8_t cond_loop;           /* 1.5.5 (#209): the loop of its LEN playing (0..COND_LOOPS - 1, seq.c seq_tick) */
#if FELUCCA_CPU2
    /* the second core: a part's render state, its own, so the two cores' parts share nothing (fx.c mix_block); in
     * the pad that keeps sizeof(track_t) a multiple of 16 (14 bytes before) */
    uint8_t lfo_wrap;            /* the LFO's phase wrapped this block: its S&H is drawn after the parts (voice.c) */
    uint32_t esync_k[3];         /* ATK's step, DEC's and REL's coefficient (Q16) this block (voice.c esync_coef) */
    uint8_t spread_on;           /* SPREAD this block (fx.c mix_part, voice.c track_render) */
    uint8_t rsv_sz[1];           /* (sizeof(track_t) a multiple of 16: below) */
#else
    uint8_t rsv_sz[14];          /* (sizeof(track_t) a multiple of 16: below) */
#endif
    int16_t armp, aholdp;        /* P_AMODE / P_AHOLD as last seen by the ISR */
    /* engine switch (voice.c engine_block): the old engine's voices fade out, then it switches */
    uint8_t xf_on, xf;           /* fading; blocks of the fade still to render */
    int16_t pe_old[8];           /* P_E0..P_E7 of the sounding engine: the fade renders with these */
    uint8_t xp_n, xp_note[4], xp_vel[4];   /* note-ons during the fade, played on the new engine */
    /* modulation matrix (mod.c): MIDI performance controllers of the track's channel, 0..127 */
    uint8_t mw, at;              /* CC1 mod wheel, channel aftertouch */
    uint8_t ex_off;              /* 127 - CC11 expression (0: full, the MIDI default) */
    uint8_t m_vel, m_key, m_vi;  /* the latest note-on: velocity, note, voice index (per-block destinations) */
    uint8_t sp_alt;              /* SPREAD: the side the next voice starts on (alternating, voice.c voice_start) */
    int16_t m_rnd;               /* .. its RAND */
    int32_t m_env;               /* the amp envelope of voice m_vi, last block (Q15) */
} track_t;
/* the audio ISR indexes trk[] with a multiply by a small immediate and a shift while the size is a multiple of 16; 1.5's
 * new track parameters (the INSERT, the filter TYPE, ENV SYNC) and state would make it no multiple (the constant
 * loaded first: +3 % on the ISR's static cost, target_budget.py): one pad, rsv_sz, keeps it */
_Static_assert(sizeof(track_t) % 16u == 0, "track_t: a multiple of 16 bytes (a cheap trk[] index on the target)");

typedef struct {
    int16_t g[G_COUNT];
    uint8_t playing, seq_mode;
    uint8_t grid;                /* 1: the keys are the DRUM grid (ui.c grid_on): only the lane keys play (seq.c);
                                  * 2: NAME (ui_name.c): no key plays; 3: SONG, A..D are its (seq.c song_key) */
    uint8_t rec;                 /* live recording armed: bit per track */
    uint8_t sel;                 /* selected track 0..NTRK-1: keys, pages, editor */
    int8_t octave;
    uint32_t tick;               /* sub-blocks since play */
    uint32_t cpu_q8;             /* audio ISR load, 1/256 */
    uint32_t master_q12;
    int32_t batt_raw;            /* smoothed ADC ch3 (battery divider), 0 = not read yet */
    uint8_t mch[NTRK];           /* 1.5.5 (#202): MIDI IN TRACK (G_ROUTE ROUTE_TRACK), each track's channel as stored: 0..15
                                  * the channel's distance up from the track's own (track i: channel (i + v) % 16, so 0, the
                                  * zeroed default, is T1..T4 on channels 1..4), MCH_OMNI (any channel no track has), MCH_OFF
                                  * (none); mch_get / mch_set. The project's, in FUN10's spare bytes (project.c PROJ_MIDI_OFF);
                                  * MENU > MIDI > T1..T4 CHANNEL */
} song_t;
#define ROUTE_SEL 1
#define ROUTE_TRACK 5                /* G_ROUTE: TRACK, each track on its own channel (song.mch) */
#define ROUTE_MPE 6                  /* G_ROUTE: MPE, single lower zone -> the MPE part (seq.c mpe_base) */
#define MCH_OMNI 16u
#define MCH_OFF 17u
#define MCH_N 18u                    /* channels 1..16, OMNI, OFF */

/* Per-channel live MIDI expression state (midi_control.c writes it; voice.c reads the voice's own
 * channel for MPE per-note bend, step 3). Declared here, not in midi_control.c, because voice.c is
 * included before it in the single TU and must read midi_ch[v->mch] every block. */
typedef struct {
    int16_t bend;                           /* signed 14-bit value, zero = centre */
    uint8_t wheel, pedal, targets;
    uint8_t at;                              /* MPE (step 5): this channel's aftertouch, 0..127 */
    uint8_t cc74;                            /* MPE (step 6): this channel's CC74 timbre, 0..127, 64 the neutral */
    uint8_t owned[NTRK];                    /* held/pedal notes per track, at most 128 per channel */
    uint8_t ready, semis, cents;
    uint8_t rpn_msb, rpn_lsb;
    uint8_t rpn;                             /* MPE: RPN 0 has set semis / cents (else the MENU's BEND RNG, mpe_bend) */
    uint8_t lift;                            /* MPE (LIFT): the last note-off's release velocity, 0 while a note sounds */
} midi_channel_t;
#define MCH_PLAY 16u                 /* MPE fork: 16 + track, a track's recorded gestures (gest_lane.c), as a channel */
#define MCH_ROLL (MCH_PLAY + NTRK)   /* ARBI: the piano roll's notes, each on its own channel (roll.c) */
#define ROLL_NCH 8u
#define MCH_END (MCH_ROLL + ROLL_NCH)   /* (a voice's mch below this: an MPE voice) */
static midi_channel_t midi_ch[MCH_END];

/* MPE expression (Seaboard 5D: STRIKE = VEL, PRESS, GLIDE = bend, SLIDE = CC74, LIFT = release velocity).
 * mpe_bend: the member channels' bend range in semitones until a channel's own RPN 0 (MENU > MIDI > BEND RNG in MPE
 * mode, which replaces T2 CHANNEL there; live, as BASE CH; default 48, the MPE spec's). mpe_own[part]: the matrix
 * (mod.c mod_begin, each block) has a slot on PRES (bit 0) / SLIDE (bit 1) / LIFT (bit 2): that gesture then goes
 * only where the slots send it; without one it keeps its default expression (voice.c mpe_expr; SLIDE also
 * eng_fm6.c's low-pass) */
#ifndef MPE_VERSION
#define MPE_VERSION "V1.0"           /* the MPE fork's own: the splash, MENU > ABOUT (FELUCCA_VERSION: the base) */
#endif
#define MPE_NAME "ARBI MPE 1"        /* the firmware's name: the splash, MENU > ABOUT, MENU > SYSTEM's version row */
#define MPE_BEND_DEF 48u
#define MPE_BEND_MAX 96u
static uint8_t mpe_bend = MPE_BEND_DEF;
/* ARBI: GLO > MIDI (ui_midip.c). midi_in_ports: which MIDI IN the notes / CCs come from, 0 USB + TRS, 1 USB, 2 TRS (realtime
 * clock not filtered: GLO > MIDI's CLOCK picks its own); midip_route: MIDI IN's routing to go back to when MPE goes OFF;
 * midi_seen_ms[1 USB, 2 TRS]: when a message last came in (the page's activity dots). Settings: favorites.factory[ENGI_DIGITAL]
 * [28] MIDIP_TAG, [29] ports | route << 2 */
static uint8_t midi_in_ports, midip_route;
static volatile uint32_t midi_seen_ms[3];
#define MIDIP_TAG 0xA7u
uint8_t mpe_base_get(void);                    /* (seq.c: BASE CH, the zone's first member channel; voice.c reads it) */
static uint8_t mpe_own[NTRK];
#define MPE_OWN_PRES 1u
#define MPE_OWN_SLIDE 2u
#define MPE_OWN_LIFT 4u
#define MPE_OWN_STRIKE 8u                    /* (MPE fork, EDIT > GESTURES: STRIKE / GLIDE routed elsewhere or OFF) */
#define MPE_OWN_GLIDE 16u

/* MPE fork, the gesture curves: each of STRIKE GLIDE SLIDE PRESS LIFT goes through a curve before it does anything
 * (its default expression, the matrix, FM6's low-pass, the pitch). Four points, values in 2 % steps (0..GEST_FULL):
 * START (0..94 %: the input where the curve leaves the bottom, a dead zone; GLIDE / SLIDE: a zone round the centre; below
 * 0, -2 .. -100 %: no dead zone, the curve starts that high instead: KNOB 1 goes along the bottom, then up the left edge),
 * then the output at a third (P1), two thirds (P2) and the whole (END) of the travel after START: a smooth curve through them
 * (cubic Hermite, Catmull-Rom slopes). SLIDE may be a V (both ways up from the centre). GEST_BYTES bytes, the same
 * layout for a sound's own and the GLOBAL default:
 *   [4g + k] gesture g's START + 51, P1 / P2 / END + 1 (0: the default, 0 / 34 / 66 / 100 %: straight, as before)
 *   [GEST_FLAGS] bits 0..4 gesture g has its own curve (a sound's; else GLOBAL's), bit 5 SLIDE is a V
 * mpe_gest[part]: a sound's, stored with it (user presets: upreset.c, the record's unused bytes; projects: track 1's,
 * project.c); every older record holds 0 = every gesture GLOBAL. mpe_gest_glob: GLOBAL's (settings_persist.c, PER5).
 * The sound only matters for the MPE part (track 1) */
/* MPE fork, GLO > REC's MODE (live recording, seq.c): OVERDUB a note joins what the step holds (as ever), REPLACE a
 * step the play head enters while recording loses its notes first, CC ONLY notes are not written (knob moves, CCs
 * and gestures are, as motion). Saved with the settings (settings_persist.c, PER5) */
enum { RM_OVERDUB, RM_REPLACE, RM_CC, RM_PERF, RM_N };   /* PERF: as DUB, one pass: at the last step REC disarms */
static uint8_t rec_mode;
static uint8_t kv_on;                        /* MPE fork, GLO > KEYS: VELOCITY from the keys ON (keyvel.c), its CURVE -5..+5 */
static int8_t kv_curve;
static void kv_apply(void);                  /* (keyvel.c on the FM-1; the host tests: ui_input.c's, nothing) */
static uint8_t perf_took;                    /* PERF: the tracks armed past their first step (seq.c seq_enter) */
static volatile uint8_t perf_end;            /* PERF: a take just ended (the UI says so) */
static uint8_t rec_ahead[NTRK];                 /* (REPLACE: a note recorded into the next step early: idx + 1, kept) */
enum { GEST_STRIKE, GEST_GLIDE, GEST_SLIDE, GEST_PRESS, GEST_LIFT, GEST_N };
enum { GK_START, GK_P1, GK_P2, GK_END, GK_N };
#define GEST_BYTES 24u
#define GEST_FLAGS 20u
#define GEST_V 0x20u
#define GEST_FULL 50                     /* 100 %: the values are 2 % steps */
#define GEST_START_MAX 47
static uint8_t mpe_gest[NTRK][GEST_BYTES];
static uint8_t mpe_gest_glob[GEST_BYTES];
/* what SAVE gave a sound in place (a tap of SAVE on GLO > STRIKE .. LIFT, ARP, ARP 2, SCL or CHORD: ui_gest.c
 * gest_save), whichever sound it is: a factory preset (engine, preset) or a user preset (its slot), without writing the
 * preset itself. GEST_TAB_N entries of GEST_TAB_E bytes: [0] 1 used, [1] the engine, [2] the factory preset, [3] the user
 * preset's slot + 1 (0: a factory one), [4..27] the curves (the layout above), [28] 1: [29..42] hold the track settings
 * SND_KEEP (each + 64: ARP, ARP 2, SCL, CHORD), which a sound load otherwise leaves alone (ui.c param_kept). Kept with
 * the settings (settings_persist.c, PER5); loading that sound again takes them (gest_tab_load: a factory preset, a user
 * preset, a Program Change of either) */
#define GEST_TAB_N 32u
#define GEST_TAB_E 44u
#define GEST_TAB_KEPT 28u
static const uint8_t SND_KEEP[14] = {P_AMODE, P_ARATE, P_AOCT, P_AGATE, P_ASWING, P_APROB, P_AHOLD, P_AORDER,
                                     P_ROOT, P_SCALE, P_QUANT, P_TRANS, P_CHRD, P_VOIC};
static uint8_t gest_tab[GEST_TAB_N * GEST_TAB_E] __attribute__((section(".pool")));
/* MPE fork, EDIT > GESTURES (ui_groute.c): where each gesture of a sound goes. mpe_rt[part][g]: GRT_DEF its default
 * expression (voice.c mpe_expr, the attack, the pitch), GRT_OFF nothing, GRT_DST + d the matrix destination d (mod.c
 * MD_PITCH .. E8: as a slot of SRC = the gesture, mod.c mod_begin; the default off). mpe_ra[part][g]: DEFAULT's amount
 * - 100 (% of the default: 0 = as ever), a destination's AMT (-64..64). All 0 = every gesture as before. SAVE keeps them
 * with the sound (gest_rt, beside gest_tab's entry; settings PER6). mpe_src_slide: the CC SLIDE comes on + 1 (0: CC74);
 * mpe_src_press: 0 channel pressure, 1 poly aftertouch, 2 + n CC n (the controller's: settings, mpe_more[1..2]) */
enum { GRT_DEF, GRT_OFF, GRT_DST };
#define GRT_MAX (GRT_DST + 19u)                      /* (MD_PITCH 1 .. E8 19) */
static uint8_t mpe_rt[NTRK][GEST_N];
static int8_t mpe_ra[NTRK][GEST_N];
static uint8_t gest_rt[GEST_TAB_N * GEST_N * 2u] __attribute__((section(".pool")));
static uint8_t mpe_src_slide, mpe_src_press;
/* MPE 2ND (ARBI, MENU > MIDI's T3 row in MPE mode): a second track for the Seaboard. mpe2_mode 0 OFF, 1..4 LAYER T1..T4
 * (every note also on that track, each note its finger's own expression: the voices carry its channel), 5..8 SPLIT
 * T1..T4 (notes below mpe2_split, the T4 row's SPLIT AT, on that track; the rest on the selected one). Live, as BASE CH */
static uint8_t mpe2_mode, mpe2_split = 60;
static inline uint32_t mpe_slide_cc(void) { return mpe_src_slide && mpe_src_slide <= 120u ? mpe_src_slide - 1u : 74u; }
/* gesture g of part tr: its default expression's share in % (0: routed elsewhere or OFF) */
static inline int32_t gr_pct(uint32_t tr, uint32_t g)
{
    return mpe_rt[tr % NTRK][g] == GRT_DEF ? 100 + mpe_ra[tr % NTRK][g] : 0;
}
static inline uint32_t gr_own(uint32_t tr)           /* the gestures not on DEFAULT (core.h MPE_OWN_*) */
{
    const uint8_t *r = mpe_rt[tr % NTRK];
    return (r[GEST_STRIKE] ? MPE_OWN_STRIKE : 0u) | (r[GEST_GLIDE] ? MPE_OWN_GLIDE : 0u) |
           (r[GEST_SLIDE] ? MPE_OWN_SLIDE : 0u) | (r[GEST_PRESS] ? MPE_OWN_PRES : 0u) | (r[GEST_LIFT] ? MPE_OWN_LIFT : 0u);
}
static int32_t gest_tab_find(uint32_t eng, uint32_t pre, uint32_t usr)
{
    uint32_t i;
    for (i = 0; i < GEST_TAB_N; i++) {
        const uint8_t *e = &gest_tab[i * GEST_TAB_E];
        if (e[0] == 1u && e[3] == usr && (usr || (e[1] == eng && e[2] == pre)))
            return (int32_t)i;
    }
    return -1;
}
static inline int32_t gest_def(uint32_t k) { return k == GK_START ? 0 : k == GK_P1 ? 17 : k == GK_P2 ? 33 : GEST_FULL; }
static inline int32_t gest_max(uint32_t k) { return k == GK_START ? GEST_START_MAX : GEST_FULL; }
static inline int32_t gest_min(uint32_t k) { return k == GK_START ? -GEST_FULL : 0; }
static inline int32_t gest_bias(uint32_t k) { return 1 - gest_min(k); }   /* stored v + bias (START 51, else 1) */
/* byte i of a curve block holding v: a value it may hold (0 the default; the flags their 6 bits) */
static inline uint8_t gest_byte_fit(uint32_t i, uint32_t v)
{
    uint32_t k = i % GK_N;
    return i == GEST_FLAGS ? (uint8_t)(v & 63u)
         : i > GEST_FLAGS && i < GEST_BYTES ? (uint8_t)v       /* (ARBI: the DEPTH fields, gest_depth) */
         : i < GEST_FLAGS && v <= (uint32_t)(gest_max(k) - gest_min(k) + 1) ? (uint8_t)v : 0u;
}
static inline int32_t gest_get(const uint8_t *b, uint32_t g, uint32_t k)
{
    uint32_t x = b[GK_N * (g % GEST_N) + k % GK_N];
    return x ? (int32_t)x - gest_bias(k % GK_N) : gest_def(k % GK_N);
}
static inline void gest_put(uint8_t *b, uint32_t g, uint32_t k, int32_t v)
{
    int32_t hi = gest_max(k % GK_N), lo = gest_min(k % GK_N);
    b[GK_N * (g % GEST_N) + k % GK_N] = (uint8_t)((v < lo ? lo : v > hi ? hi : v) + gest_bias(k % GK_N));
}
static inline int gest_own(uint32_t tr, uint32_t g) { return (mpe_gest[tr % NTRK][GEST_FLAGS] >> g) & 1u; }
/* the curve gesture g of part tr plays (its own or GLOBAL's) */
static inline const uint8_t *gest_src(uint32_t tr, uint32_t g) { return gest_own(tr, g) ? mpe_gest[tr % NTRK] : mpe_gest_glob; }
/* x 0..32767 through gesture g's curve of part tr: 0..32767 */
static int32_t gest_curve(uint32_t tr, uint32_t g, int32_t x)
{
    const uint8_t *b = gest_src(tr, g);
    int32_t s = gest_get(b, g, GK_START), p[4], m[4], t, i, u, u2, u3, y;
    p[0] = s < 0 ? -s : 0;                              /* (START below 0: the curve starts that high) */
    if (s < 0)
        s = 0;
    p[1] = gest_get(b, g, GK_P1);
    p[2] = gest_get(b, g, GK_P2);
    p[3] = gest_get(b, g, GK_END);
    if (!s && !p[0] && p[1] == 17 && p[2] == 33 && p[3] == GEST_FULL)
        return x;                                       /* (straight: as before the curves) */
    x = x < 0 ? 0 : x > 32767 ? 32767 : x;
    s = s * 32767 / GEST_FULL;
    if (x <= s)
        return p[0] * 32767 / GEST_FULL;                /* (the dead zone: 0; no dead zone: the start's height) */
    for (i = 0; i < 4; i++)
        p[i] = p[i] * 32767 / GEST_FULL;
    m[0] = p[1] - p[0];                                 /* slopes per third (Catmull-Rom; the ends one-sided) */
    m[1] = (p[2] - p[0]) / 2;
    m[2] = (p[3] - p[1]) / 2;
    m[3] = p[3] - p[2];
    t = (int32_t)(((int64_t)(x - s) * 3 << 15) / (32767 - s));   /* 0..3 x 32768 */
    i = t >> 15;
    if (i > 2) {
        i = 2;
        u = 32768;
    } else
        u = t & 32767;
    u2 = (int32_t)((int64_t)u * u >> 15);
    u3 = (int32_t)((int64_t)u2 * u >> 15);
    y = (int32_t)(((int64_t)(2 * u3 - 3 * u2 + 32768) * p[i] + (int64_t)(u3 - 2 * u2 + u) * m[i] +
                   (int64_t)(-2 * u3 + 3 * u2) * p[i + 1] + (int64_t)(u3 - u2) * m[i + 1]) >> 15);
    return y < 0 ? 0 : y > 32767 ? 32767 : y;
}
/* a bipolar gesture (GLIDE, SLIDE): x -32768..32767 through its curve both ways from the centre; SLIDE as a V: up both
 * ways (0..32767) */
static int32_t gest_curve_bi(uint32_t tr, uint32_t g, int32_t x)
{
    int32_t y = gest_curve(tr, g, x < 0 ? (x <= -32767 ? 32767 : -x) : x);
    if (g == GEST_SLIDE && (gest_src(tr, g)[GEST_FLAGS] & GEST_V))
        return y;
    return x < 0 ? -y : y;
}
/* ARBI, gesture DEPTH (GLO > STRIKE .. LIFT, OCT+: the DEPTH row): what a gesture does after its curve, per sound.
 * Eight fields of 3 bits in the curve block's spare bytes 21..23 (LE, field f at bit 3f), in the same block as the curve
 * (the sound's own when the gesture has its own curve, else GLOBAL's): saved wherever the curves are (SAVE in place,
 * user presets, the settings; a project keeps the curves only). 0 = as before (every older block: nothing changes);
 *   LEVEL  1..7: the gesture's level range in dB (6 x v: 6..42 dB), an equal-loudness (dB) law instead of the linear
 *          gain: PRESS 0 % = -range, 100 % = full; STRIKE velocity 1 = -range, 127 = full. PRESS LEVEL also holds each
 *          voice's pressure from its note-off (the Seaboard drops it to 0 just before: the tail keeps its level)
 *   BRIGHT 1..7: the cutoff amount 0, 10 .. 60 (as before: STRIKE 20, PRESS 30, SLIDE 40, LIFT -30: LIFT darkens)
 *   ATTACK 1..7: how much STRIKE speeds the attack: 1 none, 3 as before, 7 the most (a soft strike slower, a hard faster)
 *   RELEASE 1..7: how much a fast LIFT shortens the release: 1 none, 7 up to 7 x faster */
enum { GD_PRESS_LVL, GD_PRESS_BRT, GD_STRIKE_LVL, GD_STRIKE_BRT, GD_STRIKE_ATK, GD_SLIDE_BRT, GD_LIFT_BRT, GD_LIFT_REL,
       GD_N };
#define GEST_DEPTH_AT 21u
#define GD_MAX 7u
static const uint8_t GD_GEST[GD_N] = {GEST_PRESS, GEST_PRESS, GEST_STRIKE, GEST_STRIKE, GEST_STRIKE, GEST_SLIDE,
                                      GEST_LIFT, GEST_LIFT};
static inline uint32_t gd_get(const uint8_t *b, uint32_t f)
{
    uint32_t w = (uint32_t)b[GEST_DEPTH_AT] | (uint32_t)b[GEST_DEPTH_AT + 1u] << 8 | (uint32_t)b[GEST_DEPTH_AT + 2u] << 16;
    return (w >> (3u * (f % GD_N))) & 7u;
}
static inline void gd_put(uint8_t *b, uint32_t f, uint32_t v)
{
    uint32_t w = (uint32_t)b[GEST_DEPTH_AT] | (uint32_t)b[GEST_DEPTH_AT + 1u] << 8 | (uint32_t)b[GEST_DEPTH_AT + 2u] << 16;
    w = (w & ~(7u << (3u * (f % GD_N)))) | (v > GD_MAX ? GD_MAX : v) << (3u * (f % GD_N));
    b[GEST_DEPTH_AT] = (uint8_t)w;
    b[GEST_DEPTH_AT + 1u] = (uint8_t)(w >> 8);
    b[GEST_DEPTH_AT + 2u] = (uint8_t)(w >> 16);
}
/* field f of part tr's DEPTH (0: as before) */
static inline uint32_t gest_depth(uint32_t tr, uint32_t f) { return gd_get(gest_src(tr, GD_GEST[f % GD_N]), f); }
/* a DEPTH BRIGHT field: the cutoff amount it plays (def: as before) */
static inline int32_t gd_bright(uint32_t tr, uint32_t f, int32_t def)
{
    uint32_t v = gest_depth(tr, f);
    return !v ? def : (def < 0 ? -10 : 10) * (int32_t)(v - 1u);
}
/* 0 dB .. -att: the gain (Q15) of an attenuation att in dB x 256 (2^(-att / 6.02), 1/16 octave table, interpolated) */
static __attribute__((noinline)) int32_t db_gain(int32_t att)
{
    static const uint16_t T[17] = {32767, 31378, 30047, 28774, 27554, 26385, 25267, 24196, 23170, 22187, 21247, 20346,
                                   19483, 18657, 17866, 17109, 16384};
    int32_t e, n, i, f, g;
    if (att <= 0)
        return 32767;
    e = (int32_t)(((int64_t)att * 10885) >> 16);       /* octaves x 256 (1 / 6.0206) */
    n = e >> 8;
    if (n >= 15)
        return 0;
    i = (e & 255) >> 4;
    f = e & 15;
    g = T[i] + (((int32_t)T[i + 1] - T[i]) * f >> 4);
    return g >> n;
}
/* x 0..32767 (a curve's output) through a LEVEL of v (1..7): its gain, Q15 */
static inline int32_t gd_level(uint32_t v, int32_t x)
{
    x = x < 0 ? 0 : x > 32767 ? 32767 : x;
    return db_gain((int32_t)(((int64_t)(6 * 256) * (int32_t)v * (32767 - x)) >> 15));   /* (no divide: a hot path) */
}
static uint8_t gest_last_vel[NTRK];          /* ARBI: the last note-on's velocity as played (the STRIKE page's dot) */

/* a note's velocity (STRIKE) through the curve: 1..127 */
static inline uint32_t gest_vel(uint32_t tr, uint32_t vel)
{
    int32_t y = gest_curve(tr, GEST_STRIKE, (int32_t)(vel > 127u ? 127u : vel) * 258);
    return y < 129 ? 1u : (uint32_t)((y + 129) / 258 > 127 ? 127 : (y + 129) / 258);
}

static track_t trk[NTRK];        /* the instrument: four parts */
static song_t song;
#define TSEL (&trk[song.sel])    /* the selected track */
/* MIDI IN TRACK: track i's channel 0..15, MCH_OMNI or MCH_OFF (song.mch), and set */
static inline uint32_t mch_get(uint32_t i)
{
    uint32_t v = song.mch[i % NTRK];
    return v < 16u ? (v + i) & 15u : v < MCH_N ? v : (i & 15u);
}
static inline void mch_set(uint32_t i, uint32_t ch) { song.mch[i % NTRK] = (uint8_t)(ch < 16u ? (ch - i) & 15u : ch < MCH_N ? ch : 0u); }

/* SWING of a track's step clock: the track's own plus the global one, at most 100 (#31). The sequencer
 * (seq.c step_samples) and the SLICER (slicer.c sl_enter) both time steps with it. At 100 the even
 * steps are 1.4 x the straight length and the odd ones 0.6 x. */
#define SWING_MAX 100
static inline int32_t track_swing(const track_t *t)
{
    int32_t sw = t->p[P_SSWING] + song.g[G_SWING];
    return sw < 0 ? 0 : sw > SWING_MAX ? SWING_MAX : sw;
}
/* the length of step idx of a straight length `base`, swung: even steps longer, odd ones shorter */
static inline uint32_t swing_step_len(const track_t *t, uint32_t base, uint32_t idx)
{
    int32_t sw = track_swing(t) * (int32_t)base / 250;
    return base + (uint32_t)((idx & 1u) ? -sw : sw);
}

/* ----------------------------------------------------------- system --- */
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")   /* slot store before the index update */
static volatile uint32_t fm1_ms;  /* milliseconds since boot (TIMER4-based, TIMER5 ISR in main.c) */
/* boot-loop guard (main.c): two boots in a row that die in the first 30 s -> UBOOT */
#define BOOTGUARD_MAGIC 0x42475244u
struct { uint32_t magic, failed, pending; } bootguard __attribute__((section(".noinit")));
