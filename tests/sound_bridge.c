/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: the firmware's editor handler as a process, for web/test_sound.mjs: each stdin line is one SysEx frame in
 * hex (F0 .. F7); the device's answer (every frame it sent: the reply and any pushes) comes back as one stdout line of
 * hex. The same harness as tests/sound_editor_test.c (RAM NOR flash for the sound store). `sound_bridge take`: a take
 * in the piano roll too (web/test_seq.mjs). */
#define SOUND_BRIDGE 1
#include "sound_editor_test.c"
int main(int argc, char **argv)
{
    static char line[8192];
    memset(nor, 0xFF, sizeof nor);
    reset();
    snd_store_boot();
    song.g[G_ROUTE] = ROUTE_MPE;
    {   /* track 1 plays M1 9 as at power-on in ARBI MPE 1, two user presets exist */
        uint8_t a[16] = {ENGI_M1, 2};
        request(ED_PRESET, a, 2);
        a[0] = 0; memcpy(a + 1, "MY GLASS", 9); request(ED_UP_STORE, a, 10);
        load_factory(ENGI_M1, 9);
    }
#if FELUCCA_ROLL
    roll_boot();
    if (argc > 1 && !strcmp(argv[1], "take")) {   /* a phrase of fingers with their gestures, a key */
        static const uint8_t NT[] = {60, 63, 67, 70, 72, 67, 65, 63, 62, 60, 55, 58};
        uint32_t i, k;
        for (i = 0; i < sizeof NT; i++) {
            roll_note_t *r = &roll.note[i];
            r->note = NT[i];
            r->start = (uint16_t)(i * 4u * ROLL_TPS);
            r->len = (uint16_t)((3u + i % 3u * 2u) * ROLL_TPS);
            r->strike = (uint8_t)(60u + i * 5u);
            r->lift = (uint8_t)(30u + i * 7u);
            r->flags = i == 9u ? RF_PLAIN : 0u;
            for (k = 0; k < ROLL_PTS; k++) {
                r->press[k] = (uint8_t)(k < 4u ? 30u + k * 25u : 110u - (k - 4u) * 5u);
                r->slide[k] = (uint8_t)(40u + k * 4u);
                r->bend[k] = (int16_t)(i % 4u == 1u ? (int32_t)k * 20 : 0);
            }
        }
        roll.h.n = (uint16_t)sizeof NT;
    }
#else
    (void)argc; (void)argv;
#endif
    setvbuf(stdout, 0, _IOLBF, 0);
    while (fgets(line, sizeof line, stdin)) {
        uint8_t f[4096];
        uint32_t n = 0, i;
        char *p = line;
        unsigned v;
        int k;
        while (sscanf(p, "%2x%n", &v, &k) == 1 && n < sizeof f) { f[n++] = (uint8_t)v; p += k; }
        if (n < 6 || f[0] != 0xF0 || f[n - 1] != 0xF7) { puts(""); continue; }
        host_wire_n = 0; ota_frame_done();
        for (i = 0; i < n; i++) sysex_byte(f[i]);
        ed_service(); host_drain();
        if (transport_req) {                       /* (TAKE op 8: a block runs the transport, as on the FM-1) */
            uint32_t keep = host_wire_n;
            events_block(CTL);
            host_wire_n = keep;
        }
        for (i = 0; i < host_wire_n; i++) printf("%02X", host_wire[i]);
        putchar('\n');
    }
    return 0;
}
