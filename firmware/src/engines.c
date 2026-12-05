/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Engine table (order = PRESETS browsing order and the engine numbers of the editor protocol), the
 * factory patterns (SAVE > PHRASES) and the parts' sounds at power-on. */
#include "../engines/src/dsp.c"   /* Felucca-Engines (MIT): the shared DSP blocks */

/* The parts' engine memory (1.5): a part plays one engine at a time, so the engines with large per-part state
 * (engine_t.mem: PHYS's slots, GRAIN's grains and index, DRUM's lanes, FM6's notes, SLICE's reverse windows)
 * keep it in one region per part instead of an array each. The region holds the state of the engine that
 * last claimed it (eng_mem_owner); a switch to another such engine zeroes its engine_t.mem bytes, which is
 * the state each had at power-on, so a switch sounds as it did with the arrays (tests/union_test.c). State
 * that runs on across notes and switches stays outside (WHEEL's wheels, GRAIN's random numbers).
 * Sized by the largest, PHYS (3 x SYMP's slot); an engine that needs more than ENG_MEM_PART grows it for
 * every part (x NPART of the pool). Zero-initialised pool section: main.c fm1_cstart clears it. */
#define ENG_MEM_PART 12888u
static union {
    uint64_t align;
    uint8_t b[ENG_MEM_PART];
} eng_mem[NPART] __attribute__((section(".pool")));
static uint8_t eng_mem_owner[NPART];       /* engine index + 1 whose state is in the region, 0 = none (zeros) */
#define ENG_MEM(p) ((void *)eng_mem[p].b)  /* part p's region (p < NPART) */
#define ENG_MEM_FITS(name, size) _Static_assert((size) <= ENG_MEM_PART, name " state over ENG_MEM_PART")

#include "e2_presets.h"                   /* ARBI MPE 1: the Equator2-style factory sounds (tools/eq2_to_arbi.py) */
#define ENG_ANALOG ENG_ANALOG_BASE              /* (ARBI: the submodule's ANALOG, its 12 presets; ours below adds the */
#include "../engines/src/eng_analog.c"   /* Felucca-Engines (MIT): ANALOG LOFI TRIO WHEEL NOISE */
#undef ENG_ANALOG                               /*  E2 sounds after them, the rest the same: tests/e2_presets_test.c) */
static const preset_t ANALOG_PRESETS_ARBI[] = {
    {"SAW LEAD", {0, 12, 64, 0, 90, 30, 10, 64}, {4, 70, 100, 50}, 20, 1, FX(0, 10, 45, 30), PAT(4)},
    {"SOFT PAD", {0, 20, 64, 4, 60, 10, 0, 32}, {80, 90, 110, 95}, 10, 0, FX(0, 60, 20, 70), PAT(5)},
    {"SQR BASS", {1, 0, 0, 0, 50, 70, 40, 64}, {0, 60, 40, 30}, 30, 1, FX(5, 0, 10, 10), PAT(2)},
    {"PWM STR", {4, 8, 40, 0, 75, 20, 0, 48}, {60, 80, 110, 85}, 8, 0, FX(0, 50, 20, 60), PAT(5)},
    {"ACID", {0, 0, 0, 0, 50, 100, 25, 64}, {0, 55, 20, 30}, 48, 1, FX(20, 0, 45, 15), PAT(1)},
    {"SINE KEY", {3, 6, 50, 0, 127, 0, 0, 0}, {2, 80, 30, 70}, 0, 0, FX(0, 30, 25, 40), PAT(6)},
    {"RAVE", {4, 30, 64, 0, 85, 20, 30, 64}, {20, 80, 110, 60}, 10, 1, FX(30, 40, 30, 30), PAT(13)},
    {"SUB BASS", {3, 0, 0, 0, 40, 0, 20, 0}, {0, 60, 100, 20}, 0, 1, FX(0, 0, 0, 10), PAT(8)},
    {"PLUCK", {0, 8, 50, 0, 30, 40, 0, 64}, {0, 88, 0, 60}, 55, 0, FX(0, 20, 50, 30), PAT(3)},
    {"BRASS", {0, 10, 64, 0, 45, 20, 10, 64}, {35, 70, 90, 45}, 40, 0, FX(0, 20, 20, 40), PAT(6)},
    {"WIND", {0, 0, 0, 90, 30, 90, 0, 0}, {60, 90, 60, 80}, 50, 0, FX(0, 30, 30, 70), PAT(5)},
    {"STRINGS", {0, 25, 64, 0, 70, 10, 0, 32}, {70, 90, 115, 90}, 5, 0, FX(0, 60, 20, 70), PAT(5)},
    E2_ANALOG_PRESETS
};
_Static_assert(NELEM(ANALOG_PRESETS) == E2_ANALOG_BASE, "ANALOG_PRESETS_ARBI: copy the submodule's presets first");
static const engine_t ENG_ANALOG = {   /* ENG_ANALOG_BASE with ANALOG_PRESETS_ARBI (append-only: stored numbers) */
    .name = "ANALOG",
    .page_title = {"OSC", "FLT"},
    .edit = {
        {"WAVE", F_ENUM, 0, 6, 0, N_ANALOG_WAVE, 0},
        {"DTN", F_INT, 0, 127, 10, 0, "ct"},
        {"MIX", F_PCT, 0, 127, 64, 0, 0},
        {"NOIS", F_PCT, 0, 127, 0, 0, 0},
        {"CUT", F_CUTOFF, 0, 127, 90, 0, 0},
        {"RES", F_PCT, 0, 127, 30, 0, 0},
        {"DRV", F_PCT, 0, 127, 0, 0, 0},
        {"KTR", F_PCT, 0, 127, 64, 0, 0},
    },
    .presets = ANALOG_PRESETS_ARBI,
    .npresets = NELEM(ANALOG_PRESETS_ARBI),
    .note_on = analog_note_on,
    .render = analog_render,
    .desc = analog_desc,
    .knob = {P_E4, P_E5, P_ATK, P_REL},
    .keep = 0x03,                /* the filter */
};
static inline const engine_t *analog_base(void) { return &ENG_ANALOG_BASE; }   /* (tests; keeps it used) */
#include "eng_phase.c"
#include "../engines/src/eng_lofi.c"
#include "eng_sample.c"
#include "eng_formant.c"
#include "../engines/src/eng_trio.c"
#include "../engines/src/eng_wheel.c"
#include "eng_grain.c"
#include "eng_phys.c"           /* PHYS: DaisySP physical models (phys_dsp.c, MIT) */
#include "eng_drum.c"           /* DRUM: the 8-lane kit (drum_voice.c) */
#include "../engines/src/eng_noise.c"
#include "eng_fm6.c"            /* FM6: 6-operator FM, msfa ported (fm6_core.c, Apache-2.0) */
#include "fm4_convert.c"        /* DIGITAL's tables, and its sounds -> FM6 */
#if FELUCCA_FM4
#include "eng_digital.c"        /* DIGITAL: four-operator FM (retired; FELUCCA_FM4=1 builds it) */
#endif
#if FELUCCA_SLICE
#include "eng_slice.c"
#else
/* SLICE slot stub: FELUCCA_SLICE=0 builds keep storage ID 13 reserved (D2). */
static void slice_gone_note_on(struct track *t, voice_t *v) { (void)t; (void)v; }
static void slice_gone_render(struct track *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{ (void)t; (void)v; (void)out; (void)n; (void)m; }
static const engine_t ENG_SLICE_GONE = {
    .name = "SLICE",
    .page_title = {"UNAVAIL", "UNAVAIL"},
    .edit = { /* wide ranges: preserve serialized E params (D3) */
        {"E0", F_INT, -64, 127, 0, 0, 0}, {"E1", F_INT, -64, 127, 0, 0, 0},
        {"E2", F_INT, -64, 127, 0, 0, 0}, {"E3", F_INT, -64, 127, 0, 0, 0},
        {"E4", F_INT, -64, 127, 0, 0, 0}, {"E5", F_INT, -64, 127, 0, 0, 0},
        {"E6", F_INT, -64, 127, 0, 0, 0}, {"E7", F_INT, -64, 127, 0, 0, 0},
    },
    .presets = 0, .npresets = 0, .knob = {P_E0, P_E1, P_E2, P_E3},
    .note_on = slice_gone_note_on, .render = slice_gone_render,
};
#endif

/* M1 oscillator scaffold (Phase 2): stable ID 14. FELUCCA_M1=0 keeps ID reserved/unavailable (D2/D3). */
#if FELUCCA_M1
/* Phase 3: the M1 oscillator (ARBI MPE 1's own engine). Per voice:
 *   OSC 1   a wave scanned by SHAPE: SINE (0) -> TRI (42) -> SAW (85) -> PULSE (127), each step a crossfade of its
 *           two neighbours; the SHP routings (ENV / LFO DEST SHP, the matrix's SHP, MPE) move the scan around SHAPE.
 *           SAW and PULSE are polyBLEP band-limited (dsp.c); PULSE's width is WIDTH (64 = square).
 *   OSC 2   the same wave, DETUNE away from OSC 1 (bipolar, finer near 0: +-4 cents at 8, +-64 at 32, +-2.5 st at
 *           the ends) and blended in by MORPH (0: OSC 1 alone, 127: half and half)
 *   SUB     a square an octave below OSC 1, its level SUB
 *   FOLD    gain into a wavefolder (0: none, 127: ~3.5x, folded back up to four times)
 *   NOISE   white noise added before the tone filter
 *   COLOR   a 12 dB low-pass tone: 0 ~420 Hz, 64 ~3.4 kHz, 127 open; the cutoff routings (ENV / LFO / matrix
 *           FLT, MPE slide / CC74 and pressure) move it, as ANALOG's CUT.
 *   OSC 3   (ARBI MPE 1, EDIT > OSC 3: track values core.h P_O3*, the engine's 8 stay as Phase 2 locked them) one
 *           more wave, SAW SQR TRI SIN, TUNE semitones (+-24) and FINE (the DETUNE curve) from the note, mixed in by LEVEL
 *           (0: off, the sound as before; 127: half scale, as SUB). Before the fold, noise and COLOR.
 * State: ph[0] OSC 1, ph[1] OSC 2, ph[2] SUB, s[3] OSC 3's phase; s[0] s[1] the filter, s[2] the noise. No engine
 * memory (mem 0). */
static inline int32_t m1_wave(uint32_t k, uint32_t ph, uint32_t inc, uint32_t pw)
{
    switch (k) {
    case 0: return osc_sine(ph);
    case 1: return osc_tri(ph);
    case 2: return osc_saw(ph, inc);
    default: return osc_pulse(ph, inc, pw);
    }
}

static inline int32_t m1_fold(int32_t x)
{
    uint32_t k;
    for (k = 0; k < 4u; k++) {
        if (x > 32767)
            x = 65534 - x;
        else if (x < -32767)
            x = -65534 - x;
        else
            break;
    }
    return clamp(x, -32767, 32767);
}

static void m1_note_on(struct track *t, voice_t *v)
{
    (void)t;
    v->ph[1] = v->ph[0] + 0x40000000u;                /* OSC 2 a quarter cycle on: no phase cancel at DETUNE 0 */
    v->ph[2] = 0;
    v->s[3] = (int32_t)(v->ph[0] + 0x20000000u);      /* OSC 3 an eighth cycle on: no cancel at TUNE 0 FINE 0 */
    v->s[0] = v->s[1] = 0;                            /* filter */
    if (!v->s[2])
        v->s[2] = 0x2468ACE + (int32_t)v->age;        /* noise state */
}

static void m1_render(struct track *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    int32_t sh = clamp(p[P_E0] + ((m->shape - (64 << 8)) >> 8), 0, 127);
    int32_t pos = sh * 3, seg = pos / 127, w;
    int32_t det = p[P_E2], ct = det * (det < 0 ? -det : det) / 16;
    int32_t m2 = p[P_E1] * 129, m1 = 32767 - m2;      /* OSC 2: 0 .. half */
    int32_t sub = p[P_E3] * 129;                      /* SUB: 0 .. half scale */
    int32_t fold = p[P_E5], fg = 32768 + fold * 640;  /* 1x .. ~3.5x */
    int32_t nz = p[P_E6] * 200;
    int32_t cut = (56 << 8) + ((p[P_E7] * 71 << 8) / 127) + m->cutoff;
    uint32_t pw = 0x80000000u + (uint32_t)(p[P_E4] - 64) * (1u << 25);
    uint32_t inc1 = m->inc, inc2 = ct ? cents_inc(m->pitch16, ct, m->fine) : inc1, inc3 = inc1 >> 1;
    int32_t o3 = p[P_O3LVL] * 129, f3 = p[P_O3FIN], c3 = p[P_O3TUN] * 100 + f3 * (f3 < 0 ? -f3 : f3) / 16;
    static const uint8_t M1_O3_K[4] = {2, 3, 1, 0};   /* OSC 3's WAVE (params.c N_O3WAV) -> m1_wave's k */
    uint32_t k3 = M1_O3_K[(uint32_t)p[P_O3WAV] & 3u], inc4 = o3 ? cents_inc(m->pitch16, c3, m->fine) : 0, ph3 = (uint32_t)v->s[3];
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2], i, k0, k1;
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    tsvf_t flt;
    if (seg > 2) seg = 2;
    w = (pos - seg * 127) * 258;                      /* the next wave's share, Q15 */
    k0 = (uint32_t)seg;
    k1 = k0 + 1u;
    pw = (uint32_t)clamp((int32_t)(pw >> 16), 0x0C00, 0xF400) << 16;   /* 5 % .. 95 %: never a silent pulse */
    tsvf_coef(&flt, cut, 20);
    for (i = 0; i < n; i++) {
        int32_t a = m1_wave(k0, ph0, inc1, pw), b = m2 ? m1_wave(k0, ph1, inc2, pw) : 0, s;
        if (w) {
            a += mulq15(m1_wave(k1, ph0, inc1, pw) - a, w);
            if (m2)
                b += mulq15(m1_wave(k1, ph1, inc2, pw) - b, w);
        }
        s = mulq15(a, m1) + mulq15(b, m2);
        if (sub)
            s += mulq15(osc_pulse(ph2, inc3, 0x80000000u), sub);
        if (o3) {
            s += mulq15(m1_wave(k3, ph3, inc4, 0x80000000u), o3);
            ph3 += inc4;
        }
        ph0 += inc1;
        ph1 += inc2;
        ph2 += inc3;
        if (fold)
            s = m1_fold(((s >> 2) * (fg >> 2)) >> 11);
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        s = soft_knee(tsvf_lp(&flt, s >> 1, &ic1, &ic2), 16000) << 1;
        out[i] += voice_amp(s, m, i) << 1;
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->ph[2] = ph2;
    v->s[3] = (int32_t)ph3;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
}
static const param_desc_t M1_EDIT[8] = {
    {"SHAPE", F_PCT, 0, 127, 0, 0, 0},
    {"MORPH", F_PCT, 0, 127, 32, 0, 0},
    {"DETUNE", F_BIPCT, -64, 63, 0, 0, 0},
    {"SUB", F_PCT, 0, 127, 0, 0, 0},
    {"WIDTH", F_PCT, 0, 127, 64, 0, 0},
    {"FOLD", F_PCT, 0, 127, 0, 0, 0},
    {"NOISE", F_PCT, 0, 127, 0, 0, 0},
    {"COLOR", F_PCT, 0, 127, 64, 0, 0},
};
static const preset_t M1_PRESETS[] = {
    {"INIT", {0, 32, 0, 0, 64, 0, 0, 64}, {0, 40, 100, 30}, 0, 0, FX(0, 0, 0, 0)},
    {"SOFT SINE", {0, 20, 6, 0, 64, 0, 0, 70}, {10, 80, 100, 60}, 0, 0, FX(0, 30, 20, 40)},
    {"FAT SAW", {85, 127, 14, 40, 64, 0, 0, 80}, {5, 70, 100, 45}, 20, 0, FX(0, 40, 25, 35)},
    {"FOLD LEAD", {30, 40, 8, 0, 64, 70, 0, 90}, {2, 70, 90, 40}, 10, 1, FX(10, 10, 40, 25)},
    {"SUB BASS", {42, 0, 0, 100, 64, 10, 0, 50}, {0, 60, 100, 20}, 20, 1, FX(0, 0, 0, 10)},
    {"PWM PAD", {127, 90, 10, 0, 40, 0, 4, 60}, {70, 90, 110, 90}, 10, 0, FX(0, 60, 20, 70)},
    {"BREATH", {20, 64, 5, 0, 64, 20, 50, 55}, {40, 90, 90, 70}, 30, 0, FX(0, 30, 30, 60)},
    E2_M1_PRESETS                /* ARBI MPE 1: the Equator2-style sounds (e2_presets.h), from M1 7 on */
};
static const engine_t ENG_M1 = {
    .name = "M1",
    .page_title = {"OSC", "SHAPE"},
    .edit = {
        {"SHAPE", F_PCT, 0, 127, 0, 0, 0},
        {"MORPH", F_PCT, 0, 127, 32, 0, 0},
        {"DETUNE", F_BIPCT, -64, 63, 0, 0, 0},
        {"SUB", F_PCT, 0, 127, 0, 0, 0},
        {"WIDTH", F_PCT, 0, 127, 64, 0, 0},
        {"FOLD", F_PCT, 0, 127, 0, 0, 0},
        {"NOISE", F_PCT, 0, 127, 0, 0, 0},
        {"COLOR", F_PCT, 0, 127, 64, 0, 0},
    },
    .presets = M1_PRESETS, .npresets = (uint8_t)NELEM(M1_PRESETS),
    .knob = {P_E0, P_E1, P_E3, P_E7},
    .poly = 0, .sampled = 0, .oneshot = 0,
    .keep = 0x03,                /* the filter */
    .note_on = m1_note_on, .render = m1_render,
    .amp = 0, .desc = 0, .block = 0, .keys = 0,
    .ownenv = 0, .done = 0, .mem = 0,
};
#else
static void m1_gone_note_on(struct track *t, voice_t *v) { (void)t; (void)v; }
static void m1_gone_render(struct track *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{ (void)t; (void)v; (void)out; (void)n; (void)m; }
static const engine_t ENG_M1 = {
    .name = "M1",
    .page_title = {"UNAVAIL", "UNAVAIL"},
    .edit = { /* wide ranges: preserve serialized E params (D3) */
        {"E0", F_INT, -64, 127, 0, 0, 0}, {"E1", F_INT, -64, 127, 0, 0, 0},
        {"E2", F_INT, -64, 127, 0, 0, 0}, {"E3", F_INT, -64, 127, 0, 0, 0},
        {"E4", F_INT, -64, 127, 0, 0, 0}, {"E5", F_INT, -64, 127, 0, 0, 0},
        {"E6", F_INT, -64, 127, 0, 0, 0}, {"E7", F_INT, -64, 127, 0, 0, 0},
    },
    .presets = 0, .npresets = 0, .knob = {P_E0, P_E1, P_E2, P_E3},
    .note_on = m1_gone_note_on, .render = m1_gone_render,
};
#endif

/* the editor protocol, user presets and projects store these indices: append, never reorder */
static const engine_t *const ENGINES[NENGINES] = {
    &ENG_ANALOG,                 /* 0 */
#if FELUCCA_FM4
    &ENG_DIGITAL,                /* 1 (ENGI_DIGITAL) */
#else
    &ENG_FM4_GONE,               /* 1: reserved (DIGITAL, retired: its sounds convert to FM6, fm4_convert.c) */
#endif
    &ENG_PHASE,                  /* 2 */
    &ENG_LOFI,                   /* 3 */
    &ENG_SAMPLE,                 /* 4 */
    &ENG_FORMANT,                /* 5 VOICE (eng_formant.c: "voice" is a sounding note in voice.c) */
    &ENG_TRIO,                   /* 6 */
    &ENG_WHEEL,                  /* 7 */
    &ENG_GRAIN,                  /* 8 */
    &ENG_PHYS,                   /* 9 (ENGI_PHYS) */
    &ENG_DRUM,                   /* 10 (ENGI_DRUM) */
    &ENG_NOISE,                  /* 11 */
    &ENG_FM6,                    /* 12 (ENGI_FM6) */
#if FELUCCA_SLICE
    &ENG_SLICE,                  /* 13 (ENGI_SLICE) */
#else
    &ENG_SLICE_GONE,             /* 13: reserved when FELUCCA_SLICE=0 (D2 stable ID) */
#endif
    &ENG_M1,                     /* 14 (ENGI_M1, Phase 1 LOCKED) */
};

/* a track's engine number as an index (the audio paths: a compare, cheaper than % NENGINES; a bad number: 0) */
static inline uint32_t eng_idx(uint32_t e) { return e < NENGINES ? e : 0u; }

/* part t's engine memory goes to its engine (t->engine; voice.c engine_block, once a block: on a switch, after
 * the old engine's fade, before any note on the new one): zeroed (its engine_t.mem bytes) when another
 * engine's state is in it. An engine without memory leaves it as it is: a switch back finds its state. */
static void eng_mem_claim(const track_t *t)
{
    uint32_t p = (uint32_t)(t - trk), e, k, n;
    uint32_t *w;
    if (p >= NPART)
        return;
    e = eng_idx(t->engine);
    n = ENGINES[e]->mem;
    if (!n || eng_mem_owner[p] == e + 1u)
        return;
    w = (uint32_t *)ENG_MEM(p);
    for (k = 0; k < (n + 3u) / 4u; k++)
        w[k] = 0;
    eng_mem_owner[p] = (uint8_t)(e + 1u);
}

/* the sample source a track's sound plays that has no data (SAMPLE's SET, GRAIN's SRC, SLICE's SRC: an empty or
 * invalid user slot, a set or PIANO this build lacks): its name (it plays a sine: eng_sample.c smp_sine), 0 = none;
 * *code a small number for it (1.., per engine and source) so the UI says it once (ui_input.c sample_notice) */
static uint8_t snd_said[NTRK];   /* per track: the code last said, 0 = none (a project load clears them: said again) */
static const char *snd_missing(const track_t *t, uint32_t *code)
{
    const engine_t *e = ENGINES[eng_idx(t->eng_req)];
    uint32_t si = (uint32_t)t->p[P_E0] % SMP_NALL;
#if FELUCCA_SLICE
    if (e == &ENG_SLICE) {
        si = slc_src_of(t->p);
        *code = 64u + si;
        return slc_get(si) ? 0 : N_SLC_SRC[si];
    }
#endif
    if (e != &ENG_SAMPLE && e != &ENG_GRAIN)
        return 0;
    *code = (e == &ENG_GRAIN ? 32u : 1u) + si % 32u;
    return smp_set_missing(si) ? SMP_ALL_NAMES[si] : 0;
}

/* the order the engines are shown in (PRESETS browsing and its ENG knob, the EDIT layer's keys, the editor's list):
 * engine indices, never DIGITAL's reserved 1 (with FELUCCA_FM4 it follows FM6). The indices stay as they are (the
 * stores and the protocol hold them); only this table orders them */
static const uint8_t ENGINE_ORDER[NENG_SHOWN] = {
    0,                           /* ANALOG */
    12,                          /* FM6 */
#if FELUCCA_FM4
    1,                           /* DIGITAL */
#endif
    2, 3, 4, 5, 6, 7, 8, 9,      /* PHASE LOFI SAMPLE VOICE TRIO WHEEL GRAIN PHYS */
    11,                          /* NOISE */
#if FELUCCA_SLICE
    13,                          /* SLICE */
#endif
#if FELUCCA_M1
    14,                          /* M1 */
#endif
    10,                          /* DRUM */
};

/* selectable engines in ENGINE_ORDER: known-but-unavailable stubs are excluded (D2/D3). */
static int eng_known(uint32_t e) { return e < NENGINES; }
static int eng_avail(uint32_t e)
{
    if (e >= NENGINES) return 0;
    if (e == ENGI_DIGITAL && !FELUCCA_FM4) return 0;
    if (e == ENGI_SLICE && !FELUCCA_SLICE) return 0;
    if (e == ENGI_M1 && !FELUCCA_M1) return 0;
    return 1;
}
static int eng_ok(uint32_t e) { return eng_avail(e); }
static uint32_t eng_vis(uint32_t n) { return ENGINE_ORDER[n % NENG_SHOWN]; }
static uint32_t eng_rank(uint32_t e)
{
    uint32_t n;
    if (!eng_ok(e))
        e = ENGI_FM6;                            /* (DIGITAL without FELUCCA_FM4: its sounds play as FM6) */
    for (n = 0; n < NENG_SHOWN && ENGINE_ORDER[n] != e; n++)
        ;
    return n < NENG_SHOWN ? n : 0u;
}
static uint32_t eng_step(uint32_t e, int32_t dir)
{
    return eng_vis((eng_rank(e % NENGINES) + (dir > 0 ? 1u : NENG_SHOWN - 1u)) % NENG_SHOWN);
}

/* factory sequence patterns: SAVE > PHRASES loads one into the selected track (ui.c pat_load); a preset
 * only suggests one with PAT(n), loading a sound never touches the steps. Absolute notes, loaded as they
 * are (DRUM plays them as GM drums, SLICE as slices; SCL TRANS and OCT transpose): 0 = rest;
 * flags 1 = accent, 2 = slide, 4 = tie (holds the previous note). Names: at most 8 characters */
#define T_ 4
static const struct {
    const char *name;
    uint8_t note[16], flags[16];
} PATTERNS[] = {
    {"ACID", {45, 45, 57, 45, 0, 48, 45, 55, 45, 0, 57, 52, 45, 48, 0, 50},          /* 1 */
     {1, 0, 2, 0, 0, 0, 1, 2, 0, 0, 1, 0, 0, 2, 0, 1}},
    {"OFFBEAT", {0, 36, 0, 36, 0, 36, 0, 48, 0, 36, 0, 36, 0, 39, 0, 43},          /* 2 bass */
     {0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0}},
    {"MELODY", {60, 0, 67, 0, 72, 67, 0, 64, 62, 0, 69, 0, 74, 69, 0, 67},         /* 3 pluck */
     {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}},
    {"LEAD", {72, 0, 0, 74, 0, 0, 76, 0, 79, 0, 76, 0, 74, 0, 0, 0},               /* 4 */
     {1, T_, 0, 2, T_, 0, 0, 0, 1, 0, 2, 0, 0, T_, T_, 0}},
    {"PAD", {60, 0, 0, 0, 0, 0, 0, 0, 57, 0, 0, 0, 55, 0, 0, 0},                   /* 5 long notes */
     {0, T_, T_, T_, T_, T_, T_, 0, 0, T_, T_, 0, 0, T_, T_, 0}},
    {"KEYS", {0, 0, 60, 0, 0, 63, 0, 0, 0, 0, 60, 0, 0, 65, 0, 63},                /* 6 offbeat stabs */
     {0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0}},
    {"BELL", {72, 0, 0, 79, 0, 0, 84, 0, 0, 0, 76, 0, 0, 0, 0, 0},                 /* 7 sparse */
     {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {"SUB", {36, 0, 0, 0, 0, 0, 0, 36, 0, 0, 34, 0, 0, 0, 0, 0},                   /* 8 low, held */
     {1, T_, T_, T_, 0, 0, 0, 0, 0, 0, 0, T_, T_, T_, 0, 0}},
    /* SLICE (eng_slice.c): note = C4 + slice */
    {"CHOP", {60, 61, 62, 67, 64, 65, 60, 69, 68, 70, 62, 67, 72, 72, 74, 64},     /* 9 16 slices re-ordered */
     {1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0}},
    {"STUTTER", {60, 60, 61, 61, 62, 0, 63, 63, 64, 65, 65, 0, 66, 66, 66, 67},    /* 10 8 slices, repeats */
     {1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0}},
    {"SLICES", {60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75},   /* 11 in order */
     {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}},
    /* DRUM (General MIDI: 36 kick, 38 snare, 42 closed / 46 open hi-hat) */
    {"BEAT", {36, 42, 42, 42, 38, 42, 36, 42, 36, 42, 42, 36, 38, 42, 46, 42},     /* 12 */
     {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}},
    /* 16ths up a C minor arpeggio, twice: the line the ARP presets (RAVE, ARP 8BIT, ARP LEAD) suggest
     * now that the arpeggiator is the track's and a preset no longer switches it on */
    {"ARP", {48, 51, 55, 60, 63, 67, 72, 75, 48, 51, 55, 60, 63, 67, 72, 75},       /* 13 */
     {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0}},
};
#undef T_
#define NPATTERNS (sizeof PATTERNS / sizeof PATTERNS[0])

/* the parts at power-on (engine, preset, PATTERNS[n - 1] in the sequencer, 0 = empty: all are): bass, pad, lead, drums */
static const uint8_t TRK_DEF[NPART][3] = {{0, 4, 0}, {ENGI_FM6, 4, 0}, {3, 0, 0}, {ENGI_DRUM, 0, 0}}; /* ANALOG ACID,
                                                                       * FM6 PAD (was DIGITAL PAD), LOFI PULSE LD, DRUM KIT */
static uint32_t trk_def_engine(uint32_t i) { return TRK_DEF[i % NPART][0]; }
