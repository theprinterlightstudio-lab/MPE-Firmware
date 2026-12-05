/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the CHORD BOX (SCL > BOX: BOX TRK KEY SCALE). With BOX ON the lowest 12 FM-1 keys (F3..E4, keys 0..11)
 * are a chord box:
 *   white keys F G A B C D E: the chords I..VII of KEY (C..B) in MAJ or MIN (natural minor), diatonic triads;
 *   black keys F# SUS2, G# SUS4, A# DIM, C# AUG, D# 7TH: held before a white key, they change its chord; pressed while
 *   a chord sounds, it changes at once (a modifier let go leaves the chord as it is). 7TH + SUS2 together: the 9th
 *   (1-3-7-9, the fifth left out). 7TH on DIM / AUG / SUS: the minor seventh (m7b5, +7, 7sus4). Black keys alone are silent.
 * The chord plays on BOX TRK (T1..T4: its patch, its MIDI channel; a MONO / LEGATO track plays the root), its root in
 * octave 3 (C3 = MIDI 48, + KEY). One chord at a time: a new white key replaces it, its key's release ends it. Keys
 * 12..26 play as ever on the selected track; MIDI IN (the Seaboard) is not touched. Included by seq.c after chord.c
 * (the audio ISR's key loop: seq.c keyboard_block). Settings: favorites.factory[ENGI_DIGITAL][30] CBOX_TAG, [31] the
 * packed settings (settings_persist.c, cbox_pack). */
static void input_on(track_t *t, uint32_t note, uint32_t vel);   /* (seq.c, below) */
static void input_off(track_t *t, uint32_t note);
static int midi_local_held(const track_t *t, uint32_t note);
#define CBOX_KEYS 12u
#define CBOX_TAG 0xCBu
enum { CB_SUS2, CB_SUS4, CB_DIM, CB_AUG, CB_7TH, CB_NMOD };
static uint8_t cbox_on, cbox_trk = 1u, cbox_key, cbox_min;      /* SCL > BOX: BOX, TRK (0..3), KEY (0..11), MAJ / MIN */
static uint8_t cbox_mods;                    /* the black keys held (bit CB_*) */
static uint32_t cbox_held;                   /* the keys (0..11) the box took: their release is the box's */
static int8_t cbox_deg = -1;                 /* the white key's degree (0..6) whose chord sounds, -1 none */
static uint8_t cbox_t, cbox_n, cbox_vel, cbox_note[CHORD_MAX];   /* the chord sounding: its track, its notes */
/* the last chord played (HOME, SCL > BOX show it): its degree (0xFF none), root note, tones above the root (chord_name's
 * mask), 9th, a count that changes with each chord */
static struct { uint8_t deg, root, nine, gen; uint16_t mask; } cbox_last = {0xFFu, 0, 0, 0, 0};

static const uint8_t CB_SCALE[2][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};
/* key k (0..11 from F): a white key 0x10 | its degree, a black key 0x20 | its CB_* modifier */
static const uint8_t CB_KEY[CBOX_KEYS] = {0x10, 0x20 | CB_SUS2, 0x11, 0x20 | CB_SUS4, 0x12, 0x20 | CB_DIM,
                                          0x13, 0x14, 0x20 | CB_AUG, 0x15, 0x20 | CB_7TH, 0x16};

static int32_t cb_step(uint32_t minor, uint32_t i) { return CB_SCALE[minor & 1u][i % 7u] + 12 * (int32_t)(i / 7u); }

static uint8_t cbox_pack(void) { return (uint8_t)((cbox_on & 1u) | (cbox_trk & 3u) << 1 | (cbox_min & 1u) << 3 | (cbox_key % 12u) << 4); }
static void cbox_unpack(uint8_t tag, uint8_t b)
{
    cbox_on = 0; cbox_trk = 1u; cbox_min = 0; cbox_key = 0;
    if (tag != CBOX_TAG || (b >> 4) > 11u)
        return;
    cbox_on = b & 1u; cbox_trk = (b >> 1) & 3u; cbox_min = (b >> 3) & 1u; cbox_key = b >> 4;
}

/* the chord of degree deg (0..6) of KEY key, minor or major, with the modifiers mods -> out (ascending), its number;
 * *rootp its root note, *maskp its tones above the root (bit i: i semitones, chord_name's), *ninep 1: a 9th */
static uint32_t cbox_chord(uint32_t key, uint32_t minor, uint32_t deg, uint32_t mods, uint8_t *out, uint32_t *rootp,
                           uint16_t *maskp, uint32_t *ninep)
{
    const int32_t r = cb_step(minor, deg), base = 48 + (int32_t)(key % 12u) + r;
    int32_t iv[CHORD_MAX], third = cb_step(minor, deg + 2u) - r, fifth = cb_step(minor, deg + 4u) - r;
    int32_t sev = cb_step(minor, deg + 6u) - r;
    const uint32_t nine = (mods >> CB_7TH & 1u) && (mods >> CB_SUS2 & 1u);
    uint32_t n = 0, i;
    uint16_t mask = 0;
    if (mods >> CB_DIM & 1u) {
        third = 3; fifth = 6;
    } else if (mods >> CB_AUG & 1u) {
        third = 4; fifth = 8;
    }
    if (mods >> CB_SUS4 & 1u)
        third = 5;
    else if (!nine && (mods >> CB_SUS2 & 1u))
        third = 2;
    if ((mods & (1u << CB_DIM | 1u << CB_AUG | 1u << CB_SUS4)) || (!nine && (mods >> CB_SUS2 & 1u)))
        sev = 10;                                   /* an altered chord's seventh: the minor one */
    iv[n++] = 0;
    iv[n++] = third;
    if (nine) {
        iv[n++] = sev;
        iv[n++] = cb_step(minor, deg + 8u) - r;
    } else {
        iv[n++] = fifth;
        if (mods >> CB_7TH & 1u)
            iv[n++] = sev;
    }
    for (i = 0; i < n; i++) {
        int32_t x = base + iv[i];
        out[i] = (uint8_t)(x < 0 ? 0 : x > 127 ? 127 : x);
        mask |= (uint16_t)(1u << (uint32_t)(iv[i] % 12));
    }
    *rootp = (uint32_t)base;
    *maskp = mask;
    *ninep = nine;
    return n;
}

/* the chord's name ("Dm7", "Gsus4", "Cmaj9") -> b (12 bytes); its degree ("ii", "V") -> d (6 bytes) */
static void cbox_names(char *b, char *d, uint32_t deg, uint32_t root, uint16_t mask, uint32_t nine)
{
    static const char *const RN[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    uint32_t i, l;
    chord_name(b, root, mask);
    l = str_len(b);
    if (nine && l && b[l - 1u] == '7')
        b[l - 1u] = '9';
    str_cpy(d, RN[deg % 7u], 6);
    if ((mask >> 3 & 1u) && !(mask >> 4 & 1u))       /* a minor third: lower case */
        for (i = 0; d[i]; i++)
            d[i] = (char)(d[i] + 32);
}

static int cbox_takes(uint32_t k) { return cbox_on && k < CBOX_KEYS; }

/* the chord sounding ends */
static void cbox_stop(void)
{
    track_t *t = &trk[cbox_t % NTRK];
    uint32_t i, mc = trk_midi_ch(cbox_t % NTRK);
    for (i = 0; i < cbox_n; i++) {
        uint32_t x = cbox_note[i];
        if (midi_local_held(t, x))
            continue;
        input_off(t, x);
        midi_out_event(0x08u | (0x80u | mc) << 8 | x << 16);
    }
    cbox_n = 0;
}

/* the chord of cbox_deg with the modifiers held now replaces the one sounding */
static __attribute__((noinline)) void cbox_start(void)
{
    track_t *t;
    uint32_t root, nine, i, mc;
    uint16_t mask;
    cbox_stop();
    if (cbox_deg < 0)
        return;
    cbox_t = (uint8_t)(cbox_trk % NTRK);
    t = &trk[cbox_t];
    mc = trk_midi_ch(cbox_t);
    cbox_n = (uint8_t)cbox_chord(cbox_key, cbox_min, (uint32_t)cbox_deg, cbox_mods, cbox_note, &root, &mask, &nine);
    if (trk_vmode(t) != V_POLY)
        cbox_n = 1;                                 /* one voice: the root */
    for (i = 0; i < cbox_n; i++) {
        uint32_t x = cbox_note[i];
        if (midi_local_held(t, x))
            continue;
        input_on(t, x, cbox_vel);
        midi_out_event(0x09u | (0x90u | mc) << 8 | x << 16 | (uint32_t)cbox_vel << 24);
    }
    cbox_last.deg = (uint8_t)cbox_deg;
    cbox_last.root = (uint8_t)root;
    cbox_last.mask = mask;
    cbox_last.nine = (uint8_t)nine;
    cbox_last.gen++;
}

/* key k (< CBOX_KEYS) down with velocity vel / up */
static __attribute__((noinline)) void cbox_press(uint32_t k, uint32_t vel)
{
    const uint32_t c = CB_KEY[k % CBOX_KEYS];
    cbox_held |= 1u << k;
    if (c & 0x20u) {
        cbox_mods |= (uint8_t)(1u << (c & 7u));
        if (cbox_deg >= 0)
            cbox_start();
        return;
    }
    cbox_deg = (int8_t)(c & 7u);
    cbox_vel = (uint8_t)(vel ? vel : 100u);
    cbox_start();
}
static __attribute__((noinline)) void cbox_release(uint32_t k)
{
    const uint32_t c = CB_KEY[k % CBOX_KEYS];
    cbox_held &= ~(1u << k);
    if (c & 0x20u) {
        cbox_mods &= (uint8_t)~(1u << (c & 7u));
        return;
    }
    if ((int32_t)(c & 7u) == cbox_deg) {
        cbox_deg = -1;
        cbox_stop();
    }
}

/* panic: the box's chord is gone (the voices were cut) */
static void cbox_forget(void)
{
    cbox_n = 0;
    cbox_deg = -1;
    cbox_mods = 0;
}
