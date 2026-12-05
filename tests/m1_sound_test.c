/* SPDX-License-Identifier: GPL-3.0-only
 * M1 oscillator (Phase 3): the engine's render on its own (engines.c m1_render), no voice allocator:
 * sound on every preset, the pitch, every parameter acts, bounded at the corners, the SHP / FLT routings
 * (MPE slide, pressure, envelopes) move it, and its cost next to ANALOG's. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <time.h>

static int bad;
/* a voice at full amplitude: the tone filter's soft knee (16000 + its soft clip, << 1) at VOICE_FS, << 1 */
#define LIM (2 * ((((16000 + 16384) * 2) * VOICE_FS) >> 15))
static void check(const char *what, int ok)
{
    printf("m1: %-74s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

typedef struct { int32_t peak; double rms, dc; uint32_t zc; } st_t;

static void mod_at(vmod_t *m, int32_t note, int32_t cutoff, int32_t shape)
{
    memset(m, 0, sizeof *m);
    m->pitch16 = note * 16;
    m->inc = pitch_inc((uint32_t)m->pitch16);
    m->amp0 = m->amp1 = 32767;
    m->cutoff = cutoff;
    m->shape = shape;
}

/* render `blocks` blocks of one voice of engine e with the part's current parameters */
static st_t run(uint32_t e, int32_t note, int32_t cutoff, int32_t shape, uint32_t blocks)
{
    track_t *t = &trk[0];
    voice_t *v = &t->v[0];
    vmod_t m;
    int32_t out[CTL];
    st_t r = {0, 0, 0, 0};
    int32_t last = 0;
    uint32_t b, i, nsamp = 0;
    memset(v, 0, sizeof *v);
    v->note = (uint8_t)note; v->vel = 100; v->gate = v->active = 1; v->age = 7;
    v->pitch16 = v->pitch_cur = note * 16;
    ENGINES[e]->note_on(t, v);
    mod_at(&m, note, cutoff, shape);
    for (b = 0; b < blocks; b++) {
        memset(out, 0, sizeof out);
        ENGINES[e]->render(t, v, out, CTL, &m);
        if (b < blocks / 4u)                       /* skip the filter's start */
            continue;
        for (i = 0; i < CTL; i++) {
            int32_t s = out[i], a = s < 0 ? -s : s;
            if (a > r.peak) r.peak = a;
            r.rms += (double)s * s;
            r.dc += s;
            if ((last < 0) != (s < 0)) r.zc++;
            last = s;
            nsamp++;
        }
    }
    r.rms = sqrt(r.rms / nsamp);
    r.dc /= nsamp;
    return r;
}

static void set(const int8_t *e8)
{
    uint32_t k;
    for (k = 0; k < 8u; k++) trk[0].p[P_E0 + k] = e8[k];
}

/* build/m1_demo/<preset>.wav: each sound alone, C3 E3 G3 C4 then the chord's top held, at the voice level halved
 * (no ADSR, no FX: the raw oscillator). For listening before a flash */
static void wav_put32(FILE *f, uint32_t v) { fputc(v & 255, f); fputc(v >> 8 & 255, f); fputc(v >> 16 & 255, f); fputc(v >> 24, f); }
static void demo(const char *dir)
{
    const engine_t *M = ENGINES[ENGI_M1];
    static const int32_t NOTES[5] = {48, 52, 55, 60, 72};
    uint32_t pi, j, b, i;
    for (pi = 0; pi < M->npresets; pi++) {
        char path[256], nm[32];
        FILE *f;
        uint32_t frames = 5u * 12000u / CTL * CTL;
        for (i = 0; M->presets[pi].name[i] && i < 31u; i++)
            nm[i] = M->presets[pi].name[i] == ' ' ? '_' : M->presets[pi].name[i];
        nm[i] = 0;
        snprintf(path, sizeof path, "%s/%02u_%s.wav", dir, pi, nm);
        if (!(f = fopen(path, "wb")))
            return;
        fwrite("RIFF", 1, 4, f); wav_put32(f, 36 + frames * 2); fwrite("WAVEfmt ", 1, 8, f);
        wav_put32(f, 16); wav_put32(f, 1u | 1u << 16); wav_put32(f, FS); wav_put32(f, FS * 2); wav_put32(f, 2u | 16u << 16);
        fwrite("data", 1, 4, f); wav_put32(f, frames * 2);
        set(M->presets[pi].e);
        for (j = 0; j < 5u; j++) {
            track_t *t = &trk[0];
            voice_t *v = &t->v[0];
            vmod_t m;
            int32_t out[CTL];
            memset(v, 0, sizeof *v);
            v->note = (uint8_t)NOTES[j]; v->gate = v->active = 1; v->age = j;
            v->pitch16 = v->pitch_cur = NOTES[j] * 16;
            M->note_on(t, v);
            mod_at(&m, NOTES[j], 0, 64 << 8);
            for (b = 0; b < 12000u / CTL; b++) {
                int32_t fade = b < 8u ? (int32_t)b * 4096 : b > 12000u / CTL - 40u ? (int32_t)(12000u / CTL - b) * 819 : 32767;
                m.amp0 = m.amp1 = fade;
                memset(out, 0, sizeof out);
                M->render(t, v, out, CTL, &m);
                for (i = 0; i < CTL; i++) {
                    int32_t x = clamp(out[i] >> 1, -32767, 32767);
                    fputc(x & 255, f); fputc((x >> 8) & 255, f);
                }
            }
        }
        fclose(f);
    }
    printf("m1: demos in %s (one WAV per preset)\n", dir);
}

int main(int argc, char **argv)
{
    const engine_t *M = ENGINES[ENGI_M1];
    uint32_t pi, k;
    char what[128];
    host_tracks_init();
    trk[0].engine = ENGI_M1;
    trk[0].p[P_FTYPE] = 0;

    check("M1 has a render and note_on, no engine memory, keeps its filter", M->render && M->note_on && !M->mem &&
          M->keep == 0x03);
    check("presets: INIT first, at least 6 more", M->npresets >= 7 && !strcmp(M->presets[0].name, "INIT"));
    for (pi = 0; pi < M->npresets; pi++) {
        st_t r;
        set(M->presets[pi].e);
        r = run(ENGI_M1, 60, 0, 64 << 8, 400);
        snprintf(what, sizeof what, "preset %-10s sounds, bounded, no DC (peak %d rms %.0f dc %.0f)",
                 M->presets[pi].name, r.peak, r.rms, r.dc);
        check(what, r.peak > 2000 && r.peak <= LIM && r.rms > 500 && fabs(r.dc) < 0.05 * r.rms + 200);
    }

    {   /* pitch: SHAPE 0 (sine), no OSC 2 / SUB / noise, open tone: A4's zero crossings */
        static const int8_t e[8] = {0, 0, 0, 0, 64, 0, 0, 127};
        st_t r;
        double hz;
        set(e);
        r = run(ENGI_M1, 69, 0, 64 << 8, 4000);
        hz = r.zc / 2.0 / (4000.0 * 3 / 4 * CTL / FS);
        snprintf(what, sizeof what, "pitch: note 69 plays %.1f Hz (440 +- 1 %%)", hz);
        check(what, fabs(hz - 440.0) < 4.4);
        r = run(ENGI_M1, 81, 0, 64 << 8, 4000);
        hz = r.zc / 2.0 / (4000.0 * 3 / 4 * CTL / FS);
        snprintf(what, sizeof what, "pitch: note 81 plays %.1f Hz (880 +- 1 %%)", hz);
        check(what, fabs(hz - 880.0) < 8.8);
    }
    {   /* every parameter changes the sound */
        static const int8_t base[8] = {110, 40, 10, 40, 64, 30, 20, 80};   /* SAW -> PULSE: WIDTH acts */
        static const int8_t alt[8] = {0, 120, -40, 120, 20, 110, 100, 20};
        st_t r0;
        set(base);
        r0 = run(ENGI_M1, 48, 0, 64 << 8, 600);
        for (k = 0; k < 8u; k++) {
            int8_t e[8];
            st_t r;
            memcpy(e, base, 8);
            e[k] = alt[k];
            set(e);
            r = run(ENGI_M1, 48, 0, 64 << 8, 600);
            snprintf(what, sizeof what, "%-6s acts (rms %.0f -> %.0f, crossings %u -> %u)", M->edit[k].label,
                     r0.rms, r.rms, r0.zc, r.zc);
            check(what, fabs(r.rms - r0.rms) > 0.02 * r0.rms || r.zc != r0.zc);
        }
    }
    {   /* corners: every parameter at its ends, low and high notes, full routings: bounded */
        int32_t worst = 0;
        uint32_t c, ok = 1;
        for (c = 0; c < 256u; c++) {
            int8_t e[8];
            int32_t notes[3] = {12, 60, 120}, n;
            for (k = 0; k < 8u; k++)
                e[k] = (int8_t)((c >> k) & 1u ? M->edit[k].max : M->edit[k].min);
            set(e);
            for (n = 0; n < 3; n++) {
                st_t r = run(ENGI_M1, notes[n], (c & 1u) ? 127 << 8 : -(127 << 8), (c & 2u) ? 127 << 8 : 0, 60);
                if (r.peak > worst) worst = r.peak;
                ok &= r.peak <= LIM;
            }
        }
        snprintf(what, sizeof what, "256 corners x 3 notes x routings at their ends: bounded (worst %d, limit %d)", worst, LIM);
        check(what, ok);
    }
    {   /* routings: the cutoff (slide / pressure / ENV FLT) darkens and brightens, SHP moves the scan */
        static const int8_t e[8] = {85, 0, 0, 0, 64, 0, 0, 64};
        st_t lo, mid, hi, s0, s1;
        set(e);
        lo = run(ENGI_M1, 48, -(40 << 8), 64 << 8, 600);
        mid = run(ENGI_M1, 48, 0, 64 << 8, 600);
        hi = run(ENGI_M1, 48, 40 << 8, 64 << 8, 600);
        snprintf(what, sizeof what, "cutoff routing: -40 / 0 / +40 -> rms %.0f < %.0f < %.0f", lo.rms, mid.rms, hi.rms);
        check(what, lo.rms < mid.rms && mid.rms < hi.rms);
        s0 = run(ENGI_M1, 48, 0, 0, 600);
        s1 = run(ENGI_M1, 48, 0, 127 << 8, 600);
        snprintf(what, sizeof what, "shape routing moves the wave scan (rms %.0f / %.0f / %.0f)", s0.rms, mid.rms, s1.rms);
        check(what, fabs(s0.rms - mid.rms) > 0.02 * mid.rms && fabs(s1.rms - mid.rms) > 0.02 * mid.rms);
    }
    {   /* cost next to ANALOG's SAW LEAD, 8 voices */
        uint32_t e2[3] = {0, ENGI_M1, ENGI_M1}, j, b;
        double ns[3];
        for (j = 0; j < 3u; j++) {
            track_t *t = &trk[0];
            vmod_t m;
            int32_t out[CTL];
            struct timespec a, z;
            if (j == 0) { trk[0].engine = 0; set(ENGINES[0]->presets[0].e); }
            else { trk[0].engine = ENGI_M1; set(M->presets[2].e); }
            t->p[P_O3LVL] = (int16_t)(j == 2u ? 80 : 0);        /* the third: FAT SAW with OSC 3 on (a saw +12) */
            t->p[P_O3TUN] = (int16_t)(j == 2u ? 12 : 0);
            for (k = 0; k < NVOICE; k++) { memset(&t->v[k], 0, sizeof t->v[k]); ENGINES[e2[j]]->note_on(t, &t->v[k]); }
            mod_at(&m, 57, 0, 64 << 8);
            clock_gettime(CLOCK_MONOTONIC, &a);
            for (b = 0; b < 20000u; b++)
                for (k = 0; k < NVOICE; k++)
                    ENGINES[e2[j]]->render(t, &t->v[k], out, CTL, &m);
            clock_gettime(CLOCK_MONOTONIC, &z);
            ns[j] = ((z.tv_sec - a.tv_sec) * 1e9 + (z.tv_nsec - a.tv_nsec)) / (20000.0 * CTL * NVOICE);
        }
        printf("m1: cost per voice-sample: ANALOG SAW LEAD %.1f ns, M1 FAT SAW %.1f ns (%.2fx)\n", ns[0], ns[1],
               ns[1] / ns[0]);
        check("cost: M1 FAT SAW within 2x ANALOG SAW LEAD on this host", ns[1] < 2.0 * ns[0]);
        printf("m1: cost with OSC 3 on: %.1f ns (%.2fx M1 without it, %.2fx ANALOG)\n", ns[2], ns[2] / ns[1], ns[2] / ns[0]);
        check("cost: M1 FAT SAW + OSC 3 within 2.5x ANALOG SAW LEAD on this host", ns[2] < 2.5 * ns[0]);
        trk[0].p[P_O3LVL] = 0;
        trk[0].p[P_O3TUN] = 0;
    }
    if (argc > 1)
        demo(argv[1]);
    {   /* ARBI MPE 1: OSC 3 (core.h P_O3*: DIGITAL's operator slots, M1's own descriptors) */
        track_t *t = &trk[0];
        static const int8_t BASE[8] = {0, 0, 0, 0, 64, 0, 0, 127};   /* OSC 1 a sine alone, the tone open */
        st_t a, b, c;
        uint32_t w;
        int32_t worst = 0;
        set(BASE);
        a = run(ENGI_M1, 60, 0, 64 << 8, 200);
        t->p[P_O3WAV] = 3; t->p[P_O3TUN] = 12; t->p[P_O3FIN] = 20;   /* set, but LEVEL 0 */
        b = run(ENGI_M1, 60, 0, 64 << 8, 200);
        check("OSC 3: LEVEL 0 (every sound of before) renders exactly as without it", a.peak == b.peak && a.rms == b.rms &&
              a.zc == b.zc);
        t->p[P_O3LVL] = 127; t->p[P_O3FIN] = 0;                       /* a sine an octave up, as loud as OSC 1 can */
        c = run(ENGI_M1, 60, 0, 64 << 8, 200);
        sprintf(what, "OSC 3: SIN +12 at LEVEL 127 is heard (rms %.0f -> %.0f)", a.rms, c.rms);
        check(what, c.rms > a.rms * 1.08);   /* (+ a sine at half: sqrt(1.25) = 1.118) */
        t->p[P_O3TUN] = -24;
        c = run(ENGI_M1, 60, 0, 64 << 8, 200);
        check("OSC 3: TUNE -24 moves it two octaves down (no more crossings than OSC 1)", c.zc <= a.zc + 4u && c.rms != a.rms);
        set(M->presets[2].e);                                         /* FAT SAW: OSC 2, SUB, OSC 3 all at once */
        for (w = 0; w < 4u; w++) {
            int32_t tn, fn;
            for (tn = -24; tn <= 24; tn += 24)
                for (fn = -64; fn <= 63; fn += 127) {
                    t->p[P_O3WAV] = (int16_t)w; t->p[P_O3TUN] = (int16_t)tn; t->p[P_O3FIN] = (int16_t)fn;
                    t->p[P_E5] = 127;                                 /* FOLD at the top too */
                    c = run(ENGI_M1, tn < 0 ? 96 : 24, 0, 64 << 8, 60);
                    if (c.peak > worst) worst = c.peak;
                }
        }
        sprintf(what, "OSC 3: every WAVE x TUNE x FINE corner, FOLD 127: bounded (peak %d of %d)", worst, LIM);
        check(what, worst > 0 && worst <= LIM);
        t->p[P_O3LVL] = 0; t->p[P_O3WAV] = 0; t->p[P_O3TUN] = 0; t->p[P_O3FIN] = 0;
        t->eng_req = ENGI_M1;
        check("OSC 3: M1's descriptors name the slots WAVE TUNE FINE OSC3, defaults all 0 = TP's",
              !strcmp(track_desc(t, P_O3WAV)->label, "WAVE") && !strcmp(track_desc(t, P_O3TUN)->label, "TUNE") &&
              !strcmp(track_desc(t, P_O3FIN)->label, "FINE") && !strcmp(param_desc_of(ENGI_M1, P_O3LVL)->label, "OSC3") &&
              track_desc(t, P_O3TUN)->min == -24 && track_desc(t, P_O3FIN)->min == -64 &&
              !strcmp(track_desc(t, P_O3WAV)->names[0], "SAW") &&
              TP[P_O3WAV].def == 0 && TP[P_O3TUN].def == 0 && TP[P_O3FIN].def == 0 && TP[P_O3LVL].def == 0 &&
              param_fit(param_desc_of(ENGI_M1, P_O3TUN), -30) == -24);
        t->eng_req = 0;
        check("OSC 3: any other engine sees the slots as they were (DIGITAL's operator values)",
              track_desc(t, P_O3LVL) == &TP[P_O3LVL] && param_desc_of(0, P_O3TUN) == &TP[P_O3TUN]);
    }
    printf("\n%d failure(s)\n", bad);
    return bad ? 1 : 0;
}
