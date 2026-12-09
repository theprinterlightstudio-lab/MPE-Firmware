/* SPDX-License-Identifier: GPL-3.0-only
 * End-to-end channel input and external-clock tests using the real queues,
 * UART parser, ownership model, sequencer, voice renderer and UI source. */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

static void midi_test_reset(void)
{
    ui_power_on();
    memset(midi_ch, 0, sizeof midi_ch); memset(midi_notes, 0, sizeof midi_notes);
    memset(midi_owners, 0, sizeof midi_owners); memset(midi_bend_q8, 0, sizeof midi_bend_q8);
    memset(midi_bend_target, 0, sizeof midi_bend_target); memset(&midi_clock, 0, sizeof midi_clock);
    memset(&um, 0, sizeof um); memset(midi_in_source, 0, sizeof midi_in_source);
    mi_r = mi_w = 0; midi_in_overflow = 0; midi_beat_samples = 0;
    fm1_in.notes = kb_prev = 0; fm1_ms = 0; song.sel = 0;
    memset(song.mch, 0, sizeof song.mch); song.g[G_ROUTE] = 0; midi_seen = 0; memset(midi_lit_ms, 0, sizeof midi_lit_ms);
    events_block(CTL);
}
static void queued(uint32_t st, uint32_t d1, uint32_t d2, uint32_t source)
{
    midi_enqueue((st >= 0xF8u ? 0xFu : st >> 4) | st << 8 | d1 << 16 | d2 << 24, source);
    events_block(CTL);
}
static int gate_note(const track_t *t, uint32_t note)
{
    for (uint32_t i = 0; i < NVOICE; i++) if (t->v[i].active && t->v[i].gate && t->v[i].note == note) return 1;
    return 0;
}
static int controls_test(void)
{
    int bad = 0; midi_test_reset(); track_t *t = &trk[0];
    queued(0xE0, 127, 127, 1);
    bad += check("USB maximum bend is exactly the default +2 semitones", midi_bend_target[0] == 512);
    queued(0xE0, 0, 0, 1);
    bad += check("USB minimum bend is exactly the default -2 semitones", midi_bend_target[0] == -512);
    queued(0xE0, 0, 64, 1);
    bad += check("bend centre is zero", midi_bend_target[0] == 0);
    queued(0xB0, 101, 0, 1); queued(0xB0, 100, 0, 1); queued(0xB0, 6, 12, 1); queued(0xB0, 38, 50, 1);
    queued(0xE0, 127, 127, 1);
    bad += check("RPN0 supports semitone and cent bend sensitivity", midi_ch[0].semis == 12 && midi_ch[0].cents == 50 && midi_bend_target[0] == 3200);
    queued(0xB0, 99, 0, 1); queued(0xB0, 6, 24, 1);
    bad += check("selecting NRPN cancels RPN data entry", midi_ch[0].semis == 12);
    queued(0x90, 60, 100, 1); int32_t out[CTL]; int32_t before = midi_bend_q8[0];
    track_render(t, out, CTL);
    bad += check("bend is smoothed toward the target in the real voice renderer", midi_bend_q8[0] > before && midi_bend_q8[0] < midi_bend_target[0]);
    for (uint32_t i = 0; i < 64; i++) track_render(t, out, CTL);
    bad += check("bend smoothing reaches the exact target without changing saved pitch", midi_bend_q8[0] == 3200 && t->p[P_TRANS] == 0 && t->v[0].note == 60);
    queued(0xB0, 121, 0, 1);
    bad += check("Reset Controllers centres bend and preserves RPN sensitivity", !midi_bend_target[0] && midi_ch[0].semis == 12 && gate_note(t, 60));
    queued(0xB0, 1, 87, 1); queued(0xB0, 11, 23, 1); queued(0xD0, 90, 0, 1);
    bad += check("existing modwheel/expression/aftertouch stay routed to the track", t->mw == 87 && t->ex_off == 104 && t->at == 90);
    queued(0xE3, 127, 127, 1);
    bad += check("drum track ignores pitch bend", !midi_bend_target[3]);
    return bad;
}
static int sustain_test(void)
{
    int bad = 0; midi_test_reset(); track_t *t = &trk[0];
    queued(0x90, 60, 100, 1); queued(0xB0, 64, 127, 1); queued(0x80, 60, 0, 1);
    bad += check("pedal holds a released synth note and its owner", gate_note(t, 60) && midi_notes[0][60] == (1u | MIDI_PEDAL_NOTE));
    queued(0xB0, 64, 0, 1);
    bad += check("pedal release releases its held note", !gate_note(t, 60) && !midi_notes[0][60] && !midi_owners[0]);
    queued(0x90, 62, 100, 1); queued(0xB0, 64, 127, 1); queued(0xB0, 123, 0, 1);
    bad += check("All Notes Off honours sustain rather than hard-killing", gate_note(t, 62) && (midi_notes[0][62] & MIDI_PEDAL_NOTE));
    queued(0xB0, 121, 0, 1);
    bad += check("Reset Controllers releases pedal-held notes", !gate_note(t, 62) && !midi_notes[0][62]);
    queued(0x93, 36, 100, 1); queued(0xB3, 64, 127, 1); queued(0x83, 36, 0, 1);
    bad += check("drum note-offs do not accumulate pedal-held owners", !midi_notes[3][36] && !midi_owners[3]);
    queued(0x90, 67, 100, 1); queued(0xB0, 64, 127, 1); queued(0x80, 67, 0, 1); queued(0xB0, 120, 0, 1);
    bad += check("All Sound Off ignores pedal and discards all track ownership", !midi_notes[0][67] && !midi_owners[0] && !t->nheld && !gate_note(t, 67));
    return bad;
}
static int ownership_test(void)
{
    int bad = 0; midi_test_reset(); song.g[G_ROUTE] = 1; track_t *t = &trk[0];
    queued(0x94, 60, 100, 1); queued(0x95, 60, 100, 2);
    bad += check("USB/TRS channels can share one sounding note with independent owners", midi_owners[0] == 2u && gate_note(t, 60));
    queued(0x84, 60, 0, 1);
    bad += check("one channel's note-off preserves another channel's hold", midi_owners[0] == 1u && gate_note(t, 60));
    queued(0x85, 60, 0, 2);
    bad += check("last channel owner releases the shared note", !midi_owners[0] && !gate_note(t, 60));
    fm1_in.notes = 1u; events_block(CTL); uint32_t local = kb_note[0];
    queued(0x94, local, 100, 1); queued(0x84, local, 0, 1);
    bad += check("MIDI release cannot cut a still-held local keyboard note", gate_note(t, local));
    fm1_in.notes = 0; events_block(CTL);
    bad += check("local release after MIDI release ends the shared note", !gate_note(t, local));
    queued(0x94, 65, 100, 1); song.sel = 1; queued(0x84, 65, 0, 1);
    bad += check("note-off follows its note-on across selected-track changes", !gate_note(&trk[0], 65) && !midi_notes[4][65]);
    song.sel = 0; queued(0x94, 67, 100, 1); queued(0xB4, 64, 127, 1); queued(0x84, 67, 0, 1);
    panic_req |= 1u; events_block(CTL);
    queued(0x90, 67, 100, 1); queued(0xB4, 64, 0, 1);
    bad += check("preset panic forgets old pedal owners so later pedal-up preserves new notes", !midi_notes[4][67] && gate_note(&trk[0], 67));
    for (uint32_t i = 0; i <= MQ; i++) midi_enqueue(0x09u | 0x90u << 8 | 70u << 16 | 100u << 24, 1);
    events_block(CTL);
    bad += check("queue overflow recovers ownership and releases stuck notes", !midi_in_overflow && mi_r == mi_w && !midi_owners[0] && !gate_note(&trk[0], 67));
    return bad;
}
static void clock_setup(uint32_t mode)
{
    midi_test_reset(); song.g[G_CLOCK] = (int16_t)mode;
    trk[0].p[P_SLEN] = 16; trk[0].p[P_SDIV] = 2;
    for (uint32_t i = 0; i < 16; i++) trk[0].step[i] = (step_t){{(uint8_t)(60 + i)}, 1, ST_NOTE, 0, 100};
    events_block(CTL);
}
static void clock_packet(uint32_t source, uint32_t status, uint32_t ms)
{
    fm1_ms = ms;
    if (source == 2u) { um_byte(status); events_block(CTL); }
    else queued(status, 0, 0, source);
}
static void clock_to(uint32_t source, uint32_t start, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) clock_packet(source, 0xF8, start + (i * 125u) / 6u);
}
static int clock_test(uint32_t source)
{
    int bad = 0; clock_setup(source);
    clock_packet(source == 1u ? 2u : 1u, 0xFA, 1);
    bad += check(source == 1 ? "USB mode ignores TRS Start" : "TRS mode ignores USB Start", !song.playing);
    clock_packet(source, 0xFA, 2);
    bad += check(source == 1 ? "USB Start begins at step zero" : "TRS Start begins at step zero", song.playing && trk[0].seq_idx == 0u);
    clock_to(source, 2, 7);
    bad += check(source == 1 ? "USB six pulses advance exactly one 16th step" : "TRS six pulses advance exactly one 16th step", trk[0].seq_idx == 1u && song.g[G_BPM] == 120);
    fm1_ms = 132; events_block(CTL); uint16_t idx = trk[0].seq_idx; uint32_t pos = trk[0].seq_pos;
    clock_packet(source, 0xFC, 133);
    bad += check("external Stop preserves step position and releases sequence notes", !song.playing && trk[0].seq_idx == idx && trk[0].seq_pos == pos && !trk[0].seq_n);
    clock_packet(source, 0xFB, 150);
    bad += check("external Continue resumes the existing step position", song.playing && trk[0].seq_idx == idx && trk[0].seq_pos == pos);
    clock_packet(source, 0xF8, 151); fm1_ms = 672; events_block(CTL);
    bad += check("lost clock times out and releases transport notes", !song.playing && !trk[0].seq_n);
    clock_packet(source, 0xFA, 700); clock_to(source, 700, 7);
    bad += check("Start after timeout restarts cleanly at the master's phase", song.playing && trk[0].seq_idx == 1u);
    /* Original base values remain after MIDI Stop even while motion sounds. */
    trk[0].p[P_REV] = 23; motion_clear(&trk[0]); motion_set_event(&trk[0], 0, P_REV, 100);
    clock_packet(source, 0xFA, 1000); clock_packet(source, 0xF8, 1000);
    bad += check("external-clock playback applies recorded motion", trk[0].p[P_REV] == 100);
    clock_packet(source, 0xFC, 1010);
    bad += check("external Stop restores the musical parameter base", trk[0].p[P_REV] == 23);
    return bad;
}
static int clock_arp_and_boundaries(void)
{
    int bad = 0; clock_setup(1); trk[0].p[P_AMODE] = 1; trk[0].p[P_ARATE] = 2;
    queued(0x90, 60, 100, 1); queued(0x90, 64, 100, 1);
    clock_packet(1, 0xFA, 10); clock_to(1, 10, 1); uint32_t before = trk[0].arp_idx;
    clock_to(2, 20, 7);
    bad += check("wrong-source clocks cannot advance the ARP", trk[0].arp_idx == before);
    clock_to(1, 10, 7);
    bad += check("selected-source MIDI clock advances the ARP", trk[0].arp_idx > before);
    clock_setup(2); fm1_ms = 100; um_byte(0x90); um_byte(60); um_byte(0xFA); um_byte(100); events_block(CTL);
    bad += check("TRS realtime interleaving preserves the incomplete note message", gate_note(&trk[0], 60) && song.playing);
    /* Millisecond counter wraps naturally during external-clock operation. */
    clock_setup(1); clock_packet(1, 0xFA, 0xFFFFFFF0u); clock_packet(1, 0xF8, 0xFFFFFFF0u);
    clock_packet(1, 0xF8, 5u); fm1_ms = 10; events_block(CTL);
    bad += check("external clock timestamps survive uint32 millisecond wrap", song.playing && midi_clock.last_ms == 5u);
    clock_setup(1); transport_req = 1; events_block(CTL); fm1_ms = 501; events_block(CTL);
    bad += check("local PLAY waiting for missing external clock also times out", !song.playing);
    return bad;
}
/* ARP HOLD latched on an external clock: a Stop, a lost clock or a tap while stopped must not leave the arp note
 * sounding; Continue plays the latched chord again; the internal clock's free-running arp is unchanged by STOP */
static void arp_latch(uint32_t mode)
{
    midi_test_reset(); song.g[G_CLOCK] = (int16_t)mode; events_block(CTL);
    trk[0].p[P_AMODE] = 1; trk[0].p[P_AHOLD] = 1; trk[0].p[P_ARATE] = 2; trk[0].p[P_AGATE] = 120; trk[0].p[P_AOCT] = 2;
    events_block(CTL);
}
static uint32_t arp_ext_run(uint32_t ms)       /* Start, tap 60 (latched), clocks until the arp plays 72 */
{
    uint32_t i;
    clock_packet(1, 0xFA, ms); queued(0x90, 60, 100, 1); queued(0x80, 60, 0, 1);
    for (i = 0; i < 400 && trk[0].arp_note != 72; i++) clock_packet(1, 0xF8, ms + i * 21u);
    return ms + i * 21u;
}
static void idle_ms(uint32_t ms)               /* about ms of audio blocks, no MIDI */
{
    uint32_t i, ms0 = fm1_ms;
    for (i = 0; i < ms * 23u / 16u; i++) { fm1_ms = ms0 + i * 16u / 23u; events_block(CTL); }
}
static int arp_ext_stop_test(void)
{
    int bad = 0; uint32_t ms, i, off;
    arp_latch(1); ms = arp_ext_run(10);
    bad += check("ARP HOLD on the external clock plays the upper octave", trk[0].arp_note == 72 && gate_note(&trk[0], 72));
    clock_packet(1, 0xFC, ms + 5); idle_ms(2000);
    bad += check("external Stop ends the sounding ARP note", !trk[0].arp_note && !gate_note(&trk[0], 72) && !gate_note(&trk[0], 60));
    bad += check("external Stop keeps the latched HOLD chord", trk[0].nheld == 1u && trk[0].held[0] == 60u);
    ms = fm1_ms; clock_packet(1, 0xFB, ms);
    for (i = 1; i < 40 && !trk[0].arp_note; i++) clock_packet(1, 0xF8, ms + i * 21u);
    bad += check("Continue plays the latched chord again", trk[0].arp_note != 0);
    arp_latch(1); arp_ext_run(10); idle_ms(2000);
    bad += check("a lost external clock stops the transport and ends the ARP note", !song.playing && !trk[0].arp_note && !gate_note(&trk[0], 72));
    arp_latch(1); queued(0x90, 64, 100, 1); queued(0x80, 64, 0, 1);
    bad += check("a tap while the external transport is stopped sounds", trk[0].arp_note == 64);
    idle_ms(2000);
    bad += check("its ARP gate still ends in real time", !trk[0].arp_note && !gate_note(&trk[0], 64));
    arp_latch(0); transport_req = 1; events_block(CTL); queued(0x90, 60, 100, 1); queued(0x80, 60, 0, 1);
    for (i = 0; i < 4000 && trk[0].arp_note != 72; i++) events_block(CTL);
    off = trk[0].arp_off;
    transport_req = 2; events_block(CTL);
    bad += check("internal clock: STOP leaves the free-running ARP note to its gate", trk[0].arp_note == 72 && gate_note(&trk[0], 72) && trk[0].arp_off == off - CTL);
    for (i = 0; i < 4000 && (!trk[0].arp_note || trk[0].arp_note == 72); i++) events_block(CTL);
    bad += check("internal clock: the ARP keeps stepping after STOP", trk[0].arp_note && trk[0].arp_note != 72 && trk[0].nheld == 1u);
    return bad;
}
/* USB-MIDI back-pressure: full 64-byte bulk packets (16 events) faster than the audio ISR drains the ring are
 * left in the endpoint (NAK) instead of overflowing it, which would panic every sounding note */
static int usb_burst_test(void)
{
    int bad = 0; uint8_t pkt[64]; uint32_t e, k, taken = 0;
    midi_test_reset();
    queued(0x90, 48, 100, 1);
    for (e = 0; e < 16; e++) {                       /* CC7 = 100 on 16 channels */
        pkt[4 * e] = 0x0B; pkt[4 * e + 1] = (uint8_t)(0xB0 | e); pkt[4 * e + 2] = 7; pkt[4 * e + 3] = 100;
    }
    for (k = 0; k < 5; k++)                          /* 5 polls at 2 kHz before the next half drains */
        taken += (uint32_t)ep1_take(pkt, sizeof pkt);
    bad += check("a USB burst fills the MIDI ring without overflowing it", taken == 3u && !midi_in_overflow && mi_w - mi_r == 48u);
    bad += check("the packet that does not fit is refused (left for the next poll)", !ep1_take(pkt, sizeof pkt) && mi_w - mi_r == 48u);
    for (e = 0; e < 8; e++)                          /* TRS MIDI meanwhile: its 8 slots are free */
        midi_in_event(0x0Bu | 0xB1u << 8 | 1u << 16 | e << 24);
    /* (MPE fork: the eight CC1 values of one channel merge into the latest, midi_coalesce) */
    bad += check("TRS MIDI into a ring full of USB still fits (no overflow; a CC1 stream kept as its latest value)",
                 !midi_in_overflow && mi_w - mi_r == 49u && midi_in_q[(mi_w - 1u) % MQ] == (0x0Bu | 0xB1u << 8 | 1u << 16 | 7u << 24));
    events_block(CTL);
    bad += check("the ring drains with no panic: the held note keeps sounding", gate_note(&trk[0], 48) && mi_r == mi_w);
    bad += check("the refused packet is taken once the ring has room", ep1_take(pkt, sizeof pkt) && mi_w - mi_r == 16u);
    events_block(CTL);
    bad += check("the held note survives all 88 events", gate_note(&trk[0], 48) && !midi_in_overflow);
    for (k = 0; k < 3; k++) ep1_take(pkt, sizeof pkt);
    midi_in_event(0x09u | 0x90u << 8 | 50u << 16 | 100u << 24);   /* one more event: 49 used, 15 free */
    bad += check("free space below one packet refuses a whole packet", !ep1_take(pkt, sizeof pkt) && !midi_in_overflow);
    events_block(CTL);
    return bad;
}
/* MENU > MIDI > MIDI IN (ROUT; up to 1.1.5 GLO > SYSTEM, #68): CH1-4 listens to channels 1..4 only, channels 5..16 are free for other instruments
 * (notes, bend, CCs, aftertouch, panic and reset all ignored, from USB and TRS); SEL plays the selected track
 * from every channel; a switch to CH1-4 lets go of what channels 5..16 held */
static int any_gate(void)
{
    for (uint32_t i = 0; i < NTRK * NVOICE; i++) if (trk[i / NVOICE].v[i % NVOICE].active && trk[i / NVOICE].v[i % NVOICE].gate) return 1;
    return 0;
}
static int route_test(void)
{
    int bad = 0; uint32_t ch, src, owned = 0;
    midi_test_reset(); song.sel = 2;
    bad += check("ROUT defaults to CH1-4", song.g[G_ROUTE] == 0);
    for (src = 1; src <= 2u; src++)
        for (ch = 4; ch < 16u; ch++) queued(0x90 | ch, 60 + ch, 100, src);
    for (ch = 4; ch < 16u; ch++) owned |= midi_notes[ch][60 + ch];
    bad += check("CH1-4: note-ons on channels 5..16 (USB and TRS) play nothing", !any_gate() && !owned && !midi_owners[2] && !midi_hint);
    queued(0x91, 62, 100, 1); queued(0x93, 40, 100, 2);
    bad += check("CH1-4: channels 2 and 4 still play parts 2 and 4", gate_note(&trk[1], 62) && midi_notes[1][62] == 2u && midi_notes[3][40] == 4u);
    queued(0xE4, 127, 127, 1); queued(0xEF, 0, 0, 2); queued(0xE9, 127, 127, 1);
    bad += check("CH1-4: pitch bend on channels 5, 10, 16 bends no part", !midi_bend_target[0] && !midi_bend_target[1] && !midi_bend_target[2] && !midi_ch[4].bend && !midi_ch[15].bend);
    queued(0xB4, 1, 99, 1); queued(0xB9, 11, 10, 2); queued(0xDF, 77, 0, 1);
    bad += check("CH1-4: CC1 / CC11 and aftertouch on channels 5..16 reach no MOD source", !trk[2].mw && !trk[2].ex_off && !trk[2].at && !trk[0].mw && !trk[0].at);
    queued(0xB4, 101, 0, 1); queued(0xB4, 100, 0, 1); queued(0xB4, 6, 24, 1);
    bad += check("CH1-4: RPN on channel 5 changes nothing", midi_ch[4].semis != 24u);
    queued(0xB4, 64, 127, 1); queued(0x81, 62, 0, 1);
    bad += check("CH1-4: a channel 5 sustain pedal does not hold channel 2's note", !gate_note(&trk[1], 62) && !midi_notes[1][62]);
    queued(0x91, 62, 100, 1); queued(0xB1, 1, 50, 1);
    queued(0xB4, 120, 0, 1); queued(0xB9, 123, 0, 2); queued(0xBF, 121, 0, 1);
    bad += check("CH1-4: CC120 / CC123 / CC121 on channels 5..16 leave parts 1..4 sounding", gate_note(&trk[1], 62) && gate_note(&trk[3], 40) && midi_owners[1] == 1u && trk[1].mw == 50);
    queued(0xB1, 123, 0, 1); queued(0x83, 40, 0, 2);
    bad += check("CH1-4: panic on channel 2 still works", !gate_note(&trk[1], 62) && !midi_owners[1] && !midi_owners[3]);

    midi_test_reset(); song.sel = 2; song.g[G_ROUTE] = 1; trk[2].p[P_VOICE] = V_POLY; trk[2].p[P_SUS] = 127; events_block(CTL);
    queued(0x90, 60, 100, 1); queued(0x94, 62, 100, 2); queued(0x99, 64, 100, 1); queued(0x9F, 65, 100, 2);
    bad += check("SEL: channels 1, 5, 10, 16 all play the selected track", gate_note(&trk[2], 60) && gate_note(&trk[2], 62) && gate_note(&trk[2], 64) && gate_note(&trk[2], 65) && !gate_note(&trk[0], 60) && midi_owners[2] == 4u);
    queued(0xEF, 127, 127, 1); queued(0xB9, 1, 66, 2); queued(0xD4, 33, 0, 1);
    bad += check("SEL: bend, CC1 and aftertouch from channels 5..16 reach the selected track", midi_bend_target[2] == 512 && trk[2].mw == 66 && trk[2].at == 33);
    queued(0xB4, 64, 127, 1); queued(0x84, 62, 0, 2);
    bad += check("SEL: channel 5 pedal holds its note", gate_note(&trk[2], 62) && (midi_notes[4][62] & MIDI_PEDAL_NOTE));
    song.g[G_ROUTE] = 0; events_block(CTL);
    bad += check("SEL -> CH1-4 releases channels 5..16's notes (pedal-held too), keeps channel 1's",
                 !gate_note(&trk[2], 62) && !gate_note(&trk[2], 64) && !gate_note(&trk[2], 65) && gate_note(&trk[2], 60) &&
                 !midi_notes[4][62] && !midi_notes[9][64] && !midi_notes[15][65] && midi_owners[2] == 1u && !midi_ch[4].pedal);
    bad += check(".. and resets their bend: each part follows its own channel 1..4", !midi_bend_target[2] && !midi_ch[15].bend);
    queued(0x80, 60, 0, 1);
    bad += check("channel 1's note-off still releases its note after the switch", !any_gate() && !midi_owners[2]);
    return bad;
}
/* 1.2 (Discussion #143): ROUT CH5-8, CH9-12, CH13-16: tracks 1..4 on those four channels (notes, bend, CCs, the CC map,
 * panic), every other channel ignored, as CH1-4 does with 1..4; a switch between blocks lets go of the old block's
 * notes; the clock (realtime) is not a channel's: it runs whatever ROUT says; the keys send on the block's channel */
static uint32_t out_last(void) { return mo_w != mo_r ? midi_out_q[(mo_w - 1u) % MQ] : 0u; }
static int route_block_test(void)
{
    static const char *const NAME[7] = {"CH1-4", "SEL", "CH5-8", "CH9-12", "CH13-16", "TRACK", "MPE"};
    int bad = 0, ok = 1; uint32_t r, ch, i;
    ok = GP[G_ROUTE].max == 6 && GP[G_ROUTE].def == 0 && ROUTE_TRACK == 5 && ROUTE_MPE == 6;
    for (r = 0; r < 7u; r++) ok &= str_eq(GP[G_ROUTE].names[r], NAME[r]);
    bad += check("ROUT: CH1-4 SEL (stored 0 1, as before), CH5-8 CH9-12 CH13-16 appended, 1.5.5 TRACK, MPE (6)", ok);
    for (r = 2; r <= 4u; r++) {
        uint32_t b = (r - 1u) * 4u;
        midi_test_reset(); song.sel = 2; song.g[G_ROUTE] = (int16_t)r;
        trk[3].eng_req = trk[3].engine = 0u;               /* (a synth on track 4: its notes held as gates) */
        events_block(CTL);
        ok = midi_base() == (int32_t)b;
        for (ch = 0; ch < 16u; ch++) {                     /* a note on every channel: only the block's play */
            uint32_t n = 40u + ch;
            queued(0x90 | ch, n, 100, 1 + (ch & 1u));
            for (i = 0; i < NTRK; i++)
                ok &= gate_note(&trk[i], n) == (ch >= b && ch < b + 4u && i == ch - b);
        }
        queued(0xE0 | (b + 1u), 127, 127, 1); queued(0xE0 | (b ? 0u : 4u), 127, 127, 1);
        ok &= midi_bend_target[1] == 512 && !midi_bend_target[0] && !midi_bend_target[2];
        queued(0xB0 | (b + 2u), 7, 5, 1); queued(0xB0 | (b + 2u) % 16u, 1, 44, 1);
        queued(0xB0 | (b + 4u) % 16u, 7, 9, 1);           /* (the next block's first channel: ignored) */
        ok &= trk[2].p[P_LEVEL] == 5 && trk[2].mw == 44 && trk[0].p[P_LEVEL] != 9 && trk[3].p[P_LEVEL] != 9;
        queued(0xB0 | (b + 4u) % 16u, 123, 0, 1); queued(0xB0 | (b + 4u) % 16u, 120, 0, 1);
        ok &= gate_note(&trk[0], 40u + b) && gate_note(&trk[3], 43u + b);
        queued(0xB0 | (b + 3u), 123, 0, 1);
        ok &= !gate_note(&trk[3], 43u + b) && gate_note(&trk[0], 40u + b);
        bad += check(r == 2u ? "ROUT CH5-8: channels 5..8 play tracks 1..4 (notes, bend, CC map, CC1, panic); the rest ignored" :
                     r == 3u ? "ROUT CH9-12: channels 9..12 play tracks 1..4; the rest ignored" :
                               "ROUT CH13-16: channels 13..16 play tracks 1..4; the rest ignored", ok);
    }
    /* a switch between blocks: the old block's notes let go (pedal-held too), its bend reset */
    midi_test_reset(); song.g[G_ROUTE] = 2; events_block(CTL);
    queued(0x94, 60, 100, 1); queued(0xB5, 64, 127, 1); queued(0x95, 62, 100, 1); queued(0x85, 62, 0, 1); queued(0xE4, 127, 127, 1);
    ok = gate_note(&trk[0], 60) && gate_note(&trk[1], 62) && midi_bend_target[0] == 512;
    song.g[G_ROUTE] = 3; events_block(CTL);
    ok &= !gate_note(&trk[0], 60) && !gate_note(&trk[1], 62) && !midi_owners[0] && !midi_owners[1] && !midi_ch[4].bend &&
          !midi_ch[5].pedal && !midi_bend_target[0];
    queued(0x98, 64, 100, 1);
    ok &= gate_note(&trk[0], 64);
    song.g[G_ROUTE] = 1; events_block(CTL);             /* -> SEL: nothing let go (every channel heard) */
    ok &= gate_note(&trk[0], 64);
    queued(0x88, 64, 0, 1);
    ok &= !any_gate();
    bad += check("ROUT CH5-8 -> CH9-12 lets go of channels 5..8 (pedal-held too, bend reset); -> SEL keeps notes", ok);
    /* the clock is not routed: an external clock runs with ROUT CH13-16 as with CH1-4 */
    clock_setup(1); song.g[G_ROUTE] = 4; events_block(CTL);
    clock_packet(1, 0xFA, 2); clock_to(1, 2, 7);
    ok = song.playing && trk[0].seq_idx == 1u;
    clock_packet(1, 0xFC, 133);
    ok &= !song.playing;
    song.g[G_CLOCK] = 0; events_block(CTL);
    bad += check("ROUT CH13-16: the USB clock (Start, pulses, Stop) runs the transport as ever", ok);
    /* MIDI out: the keys send on the selected track's channel of the block (SEL, CH1-4: 1..4) */
    usb.config = 1;
    ok = 1;
    for (r = 0; r <= 4u; r++) {
        uint32_t want = (r >= 2u ? (r - 1u) * 4u : 0u) + 2u;
        midi_test_reset(); song.g[G_ROUTE] = (int16_t)r; song.sel = 2; mo_r = mo_w; events_block(CTL);
        fm1_in.notes = 1u << 7; events_block(CTL);
        ok &= ((out_last() >> 8) & 0xFFu) == (0x90u | want);
        fm1_in.notes = 0; events_block(CTL);
        ok &= ((out_last() >> 8) & 0xFFu) == (0x80u | want);
    }
    usb.config = 0; mo_r = mo_w;
    song.g[G_ROUTE] = 0; song.sel = 0; events_block(CTL);
    bad += check("MIDI out: the keys of track 3 send on channel 3 (CH1-4, SEL), 7 (CH5-8), 11 (CH9-12), 15 (CH13-16)", ok);
    return bad;
}
/* 1.5.5 (#202, #143): MIDI IN TRACK, each track its own channel (song.mch: MENU > MIDI > T1..T4 CHANNEL): notes, bend, CC1,
 * aftertouch, the CC map, the panic CCs, Program Change and MIDI out all follow it; OMNI takes what no track has, OFF
 * nothing; two tracks on one channel: the first; a channel change lets go of what the old channel held; the defaults
 * (channels 1..4) are CH1-4 exactly */
static void tch(uint32_t k, uint32_t ch) { menu_put(MI_TCH1 + k, ch); events_block(CTL); }
static void pc(uint32_t ch, uint32_t prog) { queued(0xC0u | ch, prog, 0, 1); }
static int route_track_test(void)
{
    int bad = 0, ok; uint32_t ch, i, r;
    midi_test_reset();
    ok = mch_get(0) == 0u && mch_get(1) == 1u && mch_get(2) == 2u && mch_get(3) == 3u && !song.mch[0] && !song.mch[3];
    ok &= menu_n(MI_TCH1) == 18u && str_eq(menu_vname(MI_TCH1, 0), "1") && str_eq(menu_vname(MI_TCH1, 15), "16") &&
          str_eq(menu_vname(MI_TCH1, MCH_OMNI), "OMNI") && str_eq(menu_vname(MI_TCH1, MCH_OFF), "OFF") &&
          str_eq(MI_NAME[MI_TCH1], "T1 CHANNEL") && str_eq(MI_NAME[MI_TCH4], "T4 CHANNEL") && MI_TAB[MI_TCH3] == MTAB_MIDI &&
          menu_get(MI_TCH2) == 1u && MI_PROJECT(MI_TCH1) && MI_PROJECT(MI_TCH4) && !MI_PROJECT(MI_LCLEAR);
    bad += check("TRACK: T1..T4 CHANNEL (MENU > MIDI) 1..16 OMNI OFF, channels 1..4 by default (song.mch all 0)", ok);
    /* the defaults: TRACK plays as CH1-4, note for note */
    for (r = 0; r < 2u; r++) {
        midi_test_reset(); song.sel = 2; song.g[G_ROUTE] = r ? ROUTE_TRACK : 0; trk[3].eng_req = trk[3].engine = 0u;
        events_block(CTL);
        ok = 1;
        for (ch = 0; ch < 16u; ch++) {
            queued(0x90 | ch, 40u + ch, 100, 1);
            for (i = 0; i < NTRK; i++)
                ok &= gate_note(&trk[i], 40u + ch) == (ch < 4u && i == ch);
            ok &= midi_slot(ch) == (ch < 4u ? (int32_t)ch : -1);
        }
        bad += check(r ? "TRACK, the default channels: channels 1..4 play tracks 1..4, 5..16 nothing (as CH1-4)" :
                         "CH1-4 (for the comparison): channels 1..4 play tracks 1..4, 5..16 nothing", ok);
    }
    /* drums on 10, bass on 2, OMNI, OFF */
    midi_test_reset(); song.sel = 3; song.g[G_ROUTE] = ROUTE_TRACK; trk[0].p[P_VOICE] = trk[2].p[P_VOICE] = V_POLY;
    events_block(CTL);
    tch(0, 9); tch(1, 1); tch(2, MCH_OMNI); tch(3, MCH_OFF);
    ok = mch_get(0) == 9u && mch_get(1) == 1u && mch_get(2) == MCH_OMNI && mch_get(3) == MCH_OFF &&
         song.mch[0] == 9u && song.mch[1] == 0u && song.mch[2] == MCH_OMNI;
    ok &= midi_slot(9) == 0 && midi_slot(1) == 1 && midi_slot(0) == 2 && midi_slot(4) == 2 && midi_slot(15) == 2;
    queued(0x99, 50, 100, 1); queued(0x91, 51, 100, 2); queued(0x94, 52, 100, 1); queued(0x90, 53, 100, 2);
    ok &= gate_note(&trk[0], 50) && gate_note(&trk[1], 51) && gate_note(&trk[2], 52) && gate_note(&trk[2], 53) &&
          !gate_note(&trk[3], 50) && !gate_note(&trk[3], 52) && midi_notes[9][50] == 1u && midi_notes[4][52] == 3u;
    bad += check("TRACK: T1 on 10, T2 on 2, T3 OMNI (every other channel), T4 OFF (none; the selected track too)", ok);
    queued(0xE9, 127, 127, 1); queued(0xB9, 1, 77, 1); queued(0xD9, 66, 0, 1); queued(0xB9, 7, 0, 1);
    ok = midi_bend_target[0] == 512 && !midi_bend_target[1] && !midi_bend_target[3] && trk[0].mw == 77 && trk[0].at == 66 &&
         trk[0].p[P_LEVEL] == 0 && trk[3].p[P_LEVEL] != 0;
    queued(0xB1, 7, 127, 1);
    ok &= trk[1].p[P_LEVEL] == TP[P_LEVEL].max;
    queued(0xB9, 123, 0, 1);
    ok &= !gate_note(&trk[0], 50) && gate_note(&trk[1], 51) && gate_note(&trk[2], 52);
    bad += check("TRACK: bend, CC1, aftertouch, the CC map (CC7) and All Notes Off on channel 10 reach T1 only", ok);
    /* MIDI LEARN: a learned CC sets its own track, from any heard channel; a channel no track hears stays ignored */
    {
        uint32_t e = 20u | 2u << 7 | (P_PAN + 1u) << 9;
        uint8_t keep[2] = {ml_tab[0], ml_tab[1]};
        ml_tab[0] = (uint8_t)e; ml_tab[1] = (uint8_t)(e >> 8);
        trk[2].p[P_PAN] = 0;
        queued(0xB9, 20, 127, 1);
        ok = trk[2].p[P_PAN] == TP[P_PAN].max && trk[0].p[P_PAN] == 0;
        tch(2, 5);                                         /* (T3 off OMNI: channel 16 heard by no track) */
        queued(0xBF, 20, 0, 1);
        ok &= trk[2].p[P_PAN] == TP[P_PAN].max;
        queued(0xB5, 20, 0, 1);
        ok &= trk[2].p[P_PAN] == TP[P_PAN].min;
        ml_tab[0] = keep[0]; ml_tab[1] = keep[1];
        bad += check("TRACK: a learned CC (T3 PAN) from channel 10 sets T3; from a channel no track hears, nothing", ok);
    }
    /* two tracks on one channel: the first */
    tch(1, 9);
    queued(0x99, 55, 100, 1);
    ok = gate_note(&trk[0], 55) && !gate_note(&trk[1], 55) && midi_slot(9) == 0;
    bad += check("TRACK: T1 and T2 both on 10: the first (T1) plays it", ok);
    /* a channel change lets go of the old channel's notes (pedal-held too) and its bend */
    midi_test_reset(); song.g[G_ROUTE] = ROUTE_TRACK; trk[0].p[P_VOICE] = V_POLY; events_block(CTL);
    tch(0, 9);
    queued(0x99, 60, 100, 1); queued(0xB9, 64, 127, 1); queued(0x99, 62, 100, 1); queued(0x89, 62, 0, 1);
    queued(0xE9, 127, 127, 1);
    ok = gate_note(&trk[0], 60) && gate_note(&trk[0], 62) && midi_bend_target[0] == 512;
    tch(0, 10);
    ok &= !gate_note(&trk[0], 60) && !gate_note(&trk[0], 62) && !midi_owners[0] && !midi_ch[9].pedal && !midi_ch[9].bend &&
          !midi_bend_target[0];
    queued(0x9A, 64, 100, 1); queued(0x99, 65, 100, 1);
    ok &= gate_note(&trk[0], 64) && !gate_note(&trk[0], 65);
    queued(0x8A, 64, 0, 1);
    ok &= !any_gate();
    bad += check("TRACK: T1 10 -> 11 lets go of channel 10 (pedal-held too, bend reset); 11 plays, 10 is ignored", ok);
    /* TRACK <-> a block */
    midi_test_reset(); song.g[G_ROUTE] = ROUTE_TRACK; events_block(CTL);
    tch(1, 10);
    queued(0x9A, 60, 100, 1);
    song.g[G_ROUTE] = 2; events_block(CTL);                /* -> CH5-8: channel 7 is T3's there */
    ok = !gate_note(&trk[1], 60) && !midi_owners[1];
    queued(0x96, 62, 100, 1);
    ok &= gate_note(&trk[2], 62);
    song.g[G_ROUTE] = ROUTE_TRACK; events_block(CTL);
    ok &= !gate_note(&trk[2], 62);
    bad += check("TRACK -> CH5-8 -> TRACK: each switch lets go of what the new routing does not hear", ok);
    /* Program Change follows it (the main loop loads it) */
    midi_test_reset(); song.g[G_ROUTE] = ROUTE_TRACK; events_block(CTL);
    set_engine_of(&trk[0], 0); set_engine_of(&trk[1], 0); set_engine_of(&trk[2], 0);
    tch(0, 9); tch(2, MCH_OFF);
    pc(9, 3); pc(2, 4); pc(0, 5);
    ok = ui.mpc[0] == (0x80u | 3u) && !ui.mpc[1] && !ui.mpc[2] && !ui.mpc[3];
    frame();
    ok &= trk[0].preset == 3 && trk[2].preset == 0;
    bad += check("TRACK: a PC on channel 10 loads T1's; on 3 (T3 OFF) and 1 (no track) nothing", ok);
    /* MIDI out: the keys of a track send on its channel (OMNI, OFF: its CH1-4 one) */
    usb.config = 1;
    ok = 1;
    for (r = 0; r < 3u; r++) {
        uint32_t set = r == 0u ? 11u : r == 1u ? MCH_OMNI : MCH_OFF, want = r ? 2u : 11u;
        midi_test_reset(); song.g[G_ROUTE] = ROUTE_TRACK; song.sel = 2; events_block(CTL);
        tch(2, set); mo_r = mo_w;
        fm1_in.notes = 1u << 7; events_block(CTL);
        ok &= ((out_last() >> 8) & 0xFFu) == (0x90u | want);
        fm1_in.notes = 0; events_block(CTL);
        ok &= ((out_last() >> 8) & 0xFFu) == (0x80u | want);
    }
    usb.config = 0; mo_r = mo_w;
    bad += check("TRACK: MIDI out of track 3's keys on its channel 12; OMNI / OFF on channel 3", ok);
    midi_test_reset();
    return bad;
}

/* 1.5.5 (#208): MIDI IN notes light their track's cushion (always); MENU > MIDI > AUTO SELECT ON selects the track they
 * play, held off while the selected track has notes (MF_HOLD_MS) and after a switch; OFF by default; not with SEL */
static int follow_test(void)
{
    int bad = 0, ok;
    midi_test_reset(); fm1_ms = 1000; frame();
    ok = menu_get(MI_MFOLLOW) == 0u && !(ui_rec_prefs & 0x80u) && str_eq(MI_NAME[MI_MFOLLOW], "AUTO SELECT") &&
         MI_TAB[MI_MFOLLOW] == MTAB_MIDI && !MI_PROJECT(MI_MFOLLOW) && PREF_MIDI_FOLLOW == (0x80u << 8);
    queued(0x91, 60, 100, 1);
    ok &= midi_seen == 2u;
    frame();
    ok &= !midi_seen && song.sel == 0u && midi_lit(1) && !midi_lit(0) && msg_is("MIDI IN -> T2");
    frames(160);
    ok &= !midi_lit(1);
    bad += check("AUTO SELECT OFF (the default): a note into T2 lights its cushion ~90 ms, says MIDI IN -> T2, T1 stays", ok);

    menu_put(MI_MFOLLOW, 1);
    ok = (ui_rec_prefs & 0x80u) && menu_get(MI_MFOLLOW) == 1u && click_mode == CLICK_OFF;   /* (its own bit) */
    queued(0x81, 60, 0, 1); queued(0x92, 61, 100, 1); frame();
    ok &= song.sel == 2u && midi_lit(2) && !msg_is("MIDI IN -> T3");
    queued(0x91, 62, 100, 1); frame();
    ok &= song.sel == 2u;                                /* (T3 just played: held off) */
    frames(300);
    queued(0x91, 63, 100, 1); frame();
    ok &= song.sel == 1u;
    bad += check("AUTO SELECT ON: a note into T3 selects it; T2 right after does not (hold-off), 300 ms later it does", ok);

    frames(300);                                         /* a chord across T1 and T4, T2 selected and quiet */
    queued(0x93, 36, 100, 1); queued(0x90, 64, 100, 1); frame();
    ok = song.sel == 0u && midi_lit(0) && midi_lit(3);
    queued(0x93, 38, 100, 1); queued(0x90, 65, 100, 1); frame();
    frames(48);
    queued(0x93, 40, 100, 1); queued(0x90, 67, 100, 1); frame();
    ok &= song.sel == 0u;
    frames(300);                                         /* T1 (selected) and T3 in one frame: the selection stays */
    queued(0x90, 69, 100, 1); queued(0x92, 69, 100, 1); frame();
    ok &= song.sel == 0u;
    bad += check("  a chord across T1 and T4: the lower selected once, no flicker; the selected track with another: stays", ok);

    frames(300);
    song.g[G_ROUTE] = ROUTE_SEL; events_block(CTL);
    queued(0x92, 50, 100, 1); frame();
    ok = song.sel == 0u && midi_lit(0);
    song.g[G_ROUTE] = ROUTE_TRACK; events_block(CTL);
    tch(3, 9);
    frames(300);
    queued(0x99, 36, 100, 1); frame();
    ok &= song.sel == 3u;
    frames(300);
    hold(B_HOME);                                        /* (the menu up: no switch) */
    queued(0x90, 48, 100, 1); frame();
    ok &= ui.menu && song.sel == 3u;
    press(B_HOME);
    menu_put(MI_MFOLLOW, 0);
    bad += check("  SEL: every note is the selected track's (no switch); TRACK: T4 on 10 selected; not with the menu up", ok);

    menu_put(MI_MFOLLOW, 1);                             /* a note in the menu or NAME: lit there, then gone */
    frames(300);
    hold(B_HOME);
    queued(0x90, 50, 100, 1); frame();
    ok = ui.menu && !midi_seen && midi_lit(0) && song.sel == 3u;
    frames(300);
    press(B_HOME);
    frames(48);
    ok &= !ui.menu && song.sel == 3u;
    name_open(NK_USER_SAVE, 5);
    queued(0x91, 50, 100, 1); frame();
    ok &= name_on() && !midi_seen && midi_lit(1) && song.sel == 3u;
    frames(300);
    name_close();
    frames(48);
    ok &= song.sel == 3u;
    menu_put(MI_MFOLLOW, 0);
    bad += check("  a note in the menu or NAME: its light there, the flag taken; no AUTO SELECT from it later", ok);

    {   /* a step held for a lock (the DRUM grid on SEQ > STEP): the selection stays until it is let go */
        track_t *t4 = &trk[3];
        uint32_t k4;
        menu_put(MI_MFOLLOW, 1);
        song.sel = 3;
        track_defaults_steps(t4);
        t4->p[P_SLEN] = 16;
        go_home();
        open_family(FAM_SEQ);
        frames(300);
        k4 = key_at(0, 4);
        fm1_in.notes |= 1u << k4; host_notes |= 1u << k4; frame();
        ok = grid_on() && lock_held() == (1u << 4);
        queued(0x90, 60, 100, 1); frame();               /* T1's channel */
        ok &= song.sel == 3u && lock_held() == (1u << 4) && midi_lit(0);
        turn(EN_K1, 3);
        ok &= motion_lock_count(t4) == 1u && !motion_lock_count(&trk[0]);
        fm1_in.notes &= ~(1u << k4); frame();
        frames(48);
        ok &= song.sel == 3u;                            /* (the note during the lock: gone) */
        frames(300);
        queued(0x90, 62, 100, 1); frame();
        ok &= song.sel == 0u;
        menu_put(MI_MFOLLOW, 0);
        bad += check("  a step held for a lock (DRUM grid): no switch while held (the lock on its own track), the next note after", ok);
    }
    midi_test_reset();
    return bad;
}

/* #103: the standard CC map, on the track the channel plays, as a knob turn (and as AUTOMATION records one) */
static int cc_map_test(void)
{
    static const struct { uint8_t cc; uint8_t id; } COMMON[] = {
        {5, P_GLIDE}, {7, P_LEVEL}, {72, P_REL}, {73, P_ATK}, {75, P_DEC}, {91, P_REV}, {93, P_CHOR}, {94, P_DLY},
    };
    int bad = 0, ok = 1; uint32_t i, e; int16_t before[P_COUNT];
    midi_test_reset();
    bad += check("power-on parts: ANALOG, FM6, LOFI, DRUM", trk[0].eng_req == 0u && trk[1].eng_req == ENGI_FM6 &&
                 trk[2].eng_req == 3u && trk[3].eng_req == ENGI_DRUM);
    for (i = 0; i < NELEM(COMMON); i++) {
        queued(0xB0, COMMON[i].cc, 127, 1);
        ok &= trk[0].p[COMMON[i].id] == TP[COMMON[i].id].max;
        queued(0xB0, COMMON[i].cc, 0, 1);
        ok &= trk[0].p[COMMON[i].id] == TP[COMMON[i].id].min;
        queued(0xB0, COMMON[i].cc, 37, 1);
        ok &= trk[0].p[COMMON[i].id] == 37;
    }
    bad += check("CC5 7 72 73 75 91 93 94: GLIDE LEVEL REL ATK DEC REV CHO DLY, 0..127 over their range", ok);
    queued(0xB0, 10, 0, 1); ok = trk[0].p[P_PAN] == -64;
    queued(0xB0, 10, 127, 1); ok &= trk[0].p[P_PAN] == 63;
    queued(0xB0, 10, 64, 1); ok &= trk[0].p[P_PAN] == 0;
    bad += check("CC10 PAN: 0 left, 64 centre, 127 right", ok);
    queued(0xB0, 74, 127, 1); queued(0xB0, 71, 0, 1);
    bad += check("CC74 / CC71 on ANALOG: CUT / RES", trk[0].p[P_E4] == 127 && trk[0].p[P_E5] == 0);
    queued(0xB1, 74, 64, 1); queued(0xB1, 74, 127, 1);
    bad += check("CC74 on FM6 (channel 2): MLVL, bipolar (127: +63)", trk[1].p[P_E2] == 63);
    memcpy(before, trk[1].p, sizeof before); queued(0xB1, 71, 99, 1);
    bad += check("CC71 on FM6 (no resonance): ignored", !memcmp(before, trk[1].p, sizeof before));
    queued(0xB3, 74, 10, 1);
    bad += check("CC74 on DRUM (channel 4): TONE", trk[3].p[P_E2] == 10);
    for (e = 0, ok = 1; e < NENGINES; e++) {   /* the table names a continuous EDIT value of every engine */
        uint32_t m = MIDI_CC_ENG[e], k;
        for (k = 0; k < 2u; k++) {
            uint32_t n = (m >> (k ? 0 : 4)) & 15u;
            const param_desc_t *d = n ? &ENGINES[e]->edit[n - 1u] : 0;
            ok &= n <= 8u && (!d || (d->fmt != F_ENUM && d->max - d->min >= 24));
        }
    }
    bad += check("every engine's CC74 / CC71 target is a continuous EDIT value (or none)", ok);
    trk[2].eng_req = trk[2].engine = 7u;               /* WHEEL: no brightness, no resonance */
    memcpy(before, trk[2].p, sizeof before); queued(0xB2, 74, 3, 1); queued(0xB2, 71, 3, 1);
    bad += check("CC74 / CC71 on WHEEL: ignored", !memcmp(before, trk[2].p, sizeof before));
    memcpy(before, trk[0].p, sizeof before);
    queued(0xB0, 121, 0, 1);
    bad += check("CC121 resets no mapped parameter (RP-015)", !memcmp(before, trk[0].p, sizeof before));
    queued(0xB0, 20, 99, 1); queued(0xB0, 76, 99, 1); queued(0xB0, 95, 99, 1);
    bad += check("CCs outside the map change nothing", !memcmp(before, trk[0].p, sizeof before));
    memcpy(before, trk[2].p, sizeof before);
    queued(0xB4, 7, 5, 1); queued(0xB9, 74, 5, 2); queued(0xBF, 91, 5, 1);
    ok = !memcmp(before, trk[2].p, sizeof before) && trk[0].p[P_LEVEL] != 5 && trk[3].p[P_LEVEL] != 5;
    bad += check("ROUT CH1-4: mapped CCs on channels 5..16 reach no part", ok);
    song.g[G_ROUTE] = 1; song.sel = 2; events_block(CTL);
    queued(0xB9, 7, 5, 2);
    bad += check("ROUT SEL: channel 10's CC7 sets the selected track's LEVEL", trk[2].p[P_LEVEL] == 5 && trk[0].p[P_LEVEL] != 5);
    song.g[G_ROUTE] = 0; song.sel = 0; events_block(CTL);

    /* AUTOMATION: the selected track armed and playing records the CC as a knob move; else it is the new base */
    midi_test_reset();
    song.rec = 1; seq_start(); events_block(CTL);
    queued(0xB0, 74, 20, 1);
    bad += check("armed and playing: CC74 records a motion event of CUT on the selected track", motion.count == 1u &&
                 motion.event[0].param == P_E4 && motion.event[0].value == 20 && (motion.event[0].place >> 6) == 0u);
    queued(0xB1, 74, 20, 1);
    bad += check("  another track (channel 2, not selected): not recorded", motion.count == 1u && trk[1].p[P_E2] != 0);
    seq_stop(); events_block(CTL);
    bad += check("  stopped: the patch's own CUT comes back", trk[0].p[P_E4] == ENGINES[0]->presets[trk[0].preset].e[4]);
    song.rec = 0;
    queued(0xB0, 74, 77, 1);
    bad += check("not armed: the CC is the new value, no event", trk[0].p[P_E4] == 77 && motion.count == 1u);
    return bad;
}
/* 1.5 (Discussion #170): MIDI LEARN. GLO + D4 on, a knob picks, a CC is learned; the map in favorites.factory[14] */
static int ml_entry(uint32_t cc, uint32_t k, uint32_t id) { return ml_cc_of(k, id) == cc + 1u; }
static int learn_test(void)
{
    int bad = 0, ok;
    uint32_t i;
    int16_t before[P_COUNT], cut, lvl;
    midi_test_reset();
    bad += check("MIDI LEARN: nothing learned at power-on (every older setting: all 0)", !ui.ml.on && !ml_count() &&
                 !ml_tab[0] && !memcmp(ml_tab, ml_tab + 1, 31));
    memcpy(before, trk[0].p, sizeof before);
    queued(0xB0, 20, 99, 1);
    bad += check("  an unlearned CC changes nothing (as before)", !memcmp(before, trk[0].p, sizeof before));

    /* on: GLO + D4 */
    lay_combo(B_GLO, white(5)); key_up(white(5)); frame();
    ok = ui.ml.on && msg_is("MIDI LEARN ON") && ui.layer == LAYER_GLO;
    ok &= ((leds_at(0) | leds_at(250)) >> white(5)) & 1u;          /* (lit: on) */
    btn_up(B_GLO); frame();
    bad += check("GLO + D4: MIDI LEARN on (the D4 cell / LED lit), the map closes with GLO", ok && ui.ml.on && !ui.layer);
    queued(0xB0, 20, 99, 1); frame();
    bad += check("  no parameter picked yet: a CC learns nothing, sets nothing", !ml_count() &&
                 !memcmp(before, trk[0].p, sizeof before));

    /* a knob picks (as it edits), a CC is learned */
    frames(300);                                                     /* (#39: the knobs quiet after a layer) */
    go_title("EDIT 2");
    cut = trk[0].p[P_E4];
    turn(EN_K1, -3);
    ok = ui.ml.pick && ui.ml.trk == 0u && ui.ml.id == P_E4 && trk[0].p[P_E4] == cut - 3 && ml_arm;
    { char b[24]; ml_line(b); ok &= str_eq(b, "T1 CUT: SEND A CC"); }
    queued(0xB0, 1, 99, 1); queued(0xB0, 64, 127, 1); queued(0xB0, 64, 0, 1); queued(0xB0, 0, 5, 1);
    frame();
    ok &= !ml_count() && ui.ml.pick;                                   /* (CC1, CC64, CC0: never learned) */
    queued(0xB0, 20, 100, 1); frame();
    ok &= ml_count() == 1u && ml_entry(20, 0, P_E4) && msg_is("CC20 -> T1 CUT") && !ui.ml.pick && !ml_arm;
    ok &= trk[0].p[P_E4] == cut - 3;                                /* (the learning CC sets nothing itself) */
    { char b[24]; ml_line(b); ok &= str_eq(b, "LEARN: TURN A KNOB"); }
    bad += check("  EDIT 2 KNOB 1 picks T1 CUT; CC1 / CC64 / CC0 are passed over; CC20 is learned", ok);
    queued(0xB0, 20, 127, 1);
    ok = trk[0].p[P_E4] == 127;
    queued(0xB2, 20, 0, 1);                                          /* (channel 3: track 3's, still T1 CUT) */
    ok &= trk[0].p[P_E4] == 0;
    turn(EN_K1, 1);
    { char b[24]; ml_line(b); ok &= str_eq(b, "T1 CUT = CC20"); }
    bad += check("  CC20 sets T1 CUT on any channel ROUT hears; the knob again shows its CC", ok);
    song.g[G_ROUTE] = 0; queued(0xB9, 20, 64, 1);
    bad += check("  ROUT CH1-4: CC20 on channel 10 is ignored as before", trk[0].p[P_E4] == 1);

    /* the standard map: a learned CC no longer reaches it; GLO's knobs pick a track's LEVEL */
    btn_down(B_GLO); frame();
    turn(EN_K2, 2);
    ok = ui.ml.pick && ui.ml.trk == 1u && ui.ml.id == P_LEVEL;
    btn_up(B_GLO); frames(300);
    queued(0xB0, 74, 10, 1); frame();
    ok &= ml_entry(74, 1, P_LEVEL) && msg_is("CC74 -> T2 LVL");
    cut = trk[0].p[P_E4];
    queued(0xB0, 74, 127, 1);
    ok &= trk[1].p[P_LEVEL] == TP[P_LEVEL].max && trk[0].p[P_E4] == cut;
    bad += check("  GLO + KNOB 2 picks T2 LEVEL; CC74 learned: T2 LEVEL, no more T1 CUT (the standard map)", ok);

    /* one CC one parameter, a parameter one CC */
    go_title("EDIT 2");
    turn(EN_K1, 1);
    queued(0xB0, 21, 0, 1); frame();
    ok = ml_count() == 2u && ml_entry(21, 0, P_E4) && !ml_entry(20, 0, P_E4);
    queued(0xB0, 20, 99, 1);
    ok &= trk[0].p[P_E4] != 99;
    turn(EN_K2, 1);                                                  /* T1 RES */
    queued(0xB0, 21, 0, 1); frame();
    ok &= ml_count() == 2u && ml_entry(21, 0, P_E5) && !ml_cc_of(0, P_E4);
    bad += check("  learning again replaces: CUT on CC21 drops CC20; CC21 on RES drops CUT's", ok);

    /* OCT- clears the picked parameter's CC; no octave */
    turn(EN_K2, -1);
    press(B_OCTDN);
    ok = !ml_cc_of(0, P_E5) && msg_is("T1 RES CC CLEARED") && song.octave == 0 && ui.ml.on;
    press(B_OCTDN);
    ok &= msg_is("NO CC TO CLEAR") && song.octave == 0;
    memcpy(before, trk[0].p, sizeof before);
    queued(0xB0, 21, 50, 1);
    ok &= !memcmp(before, trk[0].p, sizeof before) && ml_count() == 1u;
    bad += check("  OCT- clears the picked parameter's CC (OCT- again: none), no octave", ok);

    /* review 1.5: OCT- on one parameter keeps CC16 learned elsewhere (16 = ML_N was the "no CC" mark) */
    ml_learn(16, 2, P_LEVEL);
    ml_learn(30, 0, P_E5);
    turn(EN_K2, -1);                                                   /* T1 RES picked again */
    press(B_OCTDN);                                                    /* T1 RES picked: drops CC30 only */
    ok = ml_entry(16, 2, P_LEVEL) && !ml_cc_of(0, P_E5) && msg_is("T1 RES CC CLEARED");
    press(B_OCTDN);
    ok &= ml_entry(16, 2, P_LEVEL) && msg_is("NO CC TO CLEAR");
    ml_drop(16, NTRK, P_COUNT);
    bad += check("  OCT- keeps CC16 learned on another parameter", ok);

    /* full: ML_N; a CC never learned */
    for (i = 0; i < ML_N - 1u; i++)
        ml_learn(40u + i, 2, P_ATK + i);
    turn(EN_K1, 1);
    queued(0xB0, 90, 5, 1); frame();
    ok = msg_is("LEARN FULL") && ml_count() == ML_N && !ml_cc_of(0, P_E4);
    ok &= ml_learn(64, 0, P_E4) == 2u && ml_learn(1, 0, P_E4) == 2u && ml_learn(123, 0, P_E4) == 2u;
    bad += check("  16 learned: the 17th says LEARN FULL, nothing replaced; CC1 / 64 / 123 are never learned", ok);

    /* OCT+: done; a CC is no longer taken */
    press(B_OCTUP);
    ok = !ui.ml.on && msg_is("LEARN DONE") && song.octave == 0 && !ml_arm;
    queued(0xB0, 74, 0, 1);
    ok &= trk[1].p[P_LEVEL] == TP[P_LEVEL].min;
    press(B_OCTUP);
    ok &= song.octave == 1;
    song.octave = 0;
    bad += check("OCT+: LEARN DONE (the map stays, OCT± shift the octave again)", ok);
    lay_combo(B_GLO, white(5)); key_up(white(5)); btn_up(B_GLO); frame();
    lay_combo(B_GLO, white(5)); key_up(white(5)); btn_up(B_GLO); frame();
    bad += check("GLO + D4 twice: on, then LEARN DONE", !ui.ml.on && msg_is("LEARN DONE"));

    /* MENU > MIDI > LEARN CLEAR (1.5): OCT+ clears every learned CC */
    hold(B_HOME);
    turn(EN_ALGO, 1); turn(EN_ALGO, 1); turn(EN_ALGO, 1); for (i = MI_MIDIIN; i < MI_LCLEAR; i++) turn(EN_PRESET, 1);   /* (1.5.5: past T1..T4 CHANNEL) */
    ok = ui.menu == 1 && ui.menu_sel == MI_LCLEAR && menu_tab() == MTAB_MIDI && str_eq(MI_NAME[MI_LCLEAR], "LEARN CLEAR") &&
         ml_count() == ML_N && oct_leds() == OCT_BREATH && !menu_valued(MI_LCLEAR) && menu_valued(MI_MIDIIN);
    turn(EN_K1, 3); press(B_OCTDN);
    ok &= ml_count() == ML_N && ui.menu == 1;                           /* (knobs, OCT-: nothing) */
    press(B_OCTUP);
    ok &= !ml_count() && msg_is("LEARN CLEARED") && ui.menu == 1 && song.octave == 0 && oct_leds() == 0u;
    memcpy(before, trk[1].p, sizeof before);
    press(B_HOME);
    queued(0xB0, 74, 3, 1);
    ok &= !memcmp(before, trk[1].p, sizeof before) && trk[0].p[P_E4] == 3;   /* (CC74: the standard map again) */
    hold(B_HOME); press(B_OCTUP);
    ok &= msg_is("NOTHING LEARNED") && ui.menu_sel == MI_LCLEAR;
    press(B_HOME);
    bad += check("MENU > MIDI > LEARN CLEAR: OCT+ clears every CC (LEARN CLEARED; none: NOTHING LEARNED)", ok);

    /* the stored codes with 1.5's parameters (the INSERT 96..100, TYPE 101, ESYNC 102, P_E0 103): a common parameter
     * id + 1, below ML_E0; an engine one ML_E0 + k whatever P_E0 is; every id back as it went in */
    ok = P_E0 == 103u && P_COUNT == 111u && P_E0 < ML_E0;
    for (i = 0; i < P_COUNT; i++)
        ok &= ml_id(ml_code(i)) == i && (i < P_E0 ? ml_code(i) == i + 1u && ml_code(i) < ML_E0 : ml_code(i) == ML_E0 + i - P_E0);
    ok &= ml_id(0) == P_COUNT && ml_id(P_E0 + 1u) == P_COUNT && ml_id(ML_E0 - 1u) == P_COUNT;   /* (no such parameter) */
    memset(favorites.ml, 0, sizeof favorites.ml);
    ok &= ml_learn(30, 1, P_IMIX) == 1u && ml_learn(31, 2, P_ESYNC) == 1u && ml_learn(33, 3, P_E0 + 3u) == 1u;
    ok &= ml_get(0) == (30u | 1u << 7 | (P_IMIX + 1u) << 9) && ml_get(1) == (31u | 2u << 7 | (P_ESYNC + 1u) << 9) &&
          ml_get(2) == (33u | 3u << 7 | (ML_E0 + 3u) << 9);
    queued(0xB0, 30, 0, 1);
    queued(0xB0, 31, 127, 1);
    queued(0xB0, 33, 127, 1);
    ok &= trk[1].p[P_IMIX] == 0 && trk[2].p[P_ESYNC] == 1 && trk[3].p[P_E0 + 3u] == param_desc_of(eng_idx(trk[3].eng_req), P_E0 + 3u)->max;
    bad += check("MIDI LEARN codes with 1.5's P_E0 103: common ids + 1 (INSERT MIX, ESYNC), engine ML_E0 + k; all ids round trip", ok);
    memset(favorites.ml, 0, sizeof favorites.ml);
    return bad;
}
/* 1.5.1 (#179): MIDI Program Change. The audio side only notes it (ui.mpc); the main loop loads it, as PRESETS
 * numbers the engine's sounds (aliases skipped), DRUM's kits (retired variants skipped), FM6's presets then its
 * voice bank; past the last: ignored */
static uint32_t pc_bank_k;                               /* the bank voice pc_bank_read was last asked for */
static int pc_bank_read(uint32_t k, uint8_t *pk)
{
    pc_bank_k = k;
    memcpy(pk, FM6_FACTORY[(k + 2u) % FM6_NFACTORY], FM6_PACKED);
    return 0;
}
static int pc_test(void)
{
    int bad = 0, ok;
    uint32_t e, n, k;
    int32_t last;
    track_t *t = &trk[0], was, got;
    midi_test_reset();
    set_engine_of(t, 0);                                 /* ANALOG */
    t->p[P_LEVEL] = 90; t->p[P_AMODE] = 2; t->p[P_SLCR] = SL_GATE;
    t->p[P_ITYPE] = 1; t->p[P_FTYPE] = 1; t->p[P_ESYNC] = 1; t->p[P_E4] = 11;
    my_steps(t);
    was = *t;
    pc(0, 3);
    ok = !memcmp(was.p, t->p, sizeof was.p) && t->preset == was.preset && ui.mpc[0] == (0x80u | 3u) && !ui.mpc[1];
    bad += check("PC on ch 1: the audio side only notes it (track 1, program 3), nothing loaded there", ok);
    frame();
    got = *t;
    bad += check("  the main loop loads track 1's preset 3", t->preset == 3 && t->eng_req == 0 && !ui.mpc[0]);
    *t = was;
    apply_preset_to(t, 3);
    ok = !memcmp(got.p, t->p, sizeof got.p) && !memcmp(got.step, was.step, sizeof got.step);
    ok &= got.p[P_LEVEL] == 90 && got.p[P_AMODE] == 2 && got.p[P_SLCR] == SL_GATE;
    ok &= got.p[P_ITYPE] == TP[P_ITYPE].def && got.p[P_FTYPE] == TP[P_FTYPE].def && got.p[P_ESYNC] == TP[P_ESYNC].def;
    bad += check("  as PRESETS loads it: steps, LEVEL, ARP, SLICER kept; INSERT, TYPE, ESYNC the preset's", ok);

    /* a run of them: the last wins, one undo */
    midi_test_reset();
    set_engine_of(t, 0);
    undo.keep = 0;                                       /* (the PCs' own undo copy) */
    was = *t;
    pc(0, 2); pc(0, 5);
    frame();
    ok = t->preset == 5;
    pc(0, 1); frame();
    ok &= t->preset == 1;
    hold(B_SAVE);
    ok &= same_sound(t, &was) && msg_is("UNDO/REDO T1");
    bad += check("  two before a frame: the last loads; a run of PCs is one undo (SAVE held: the sound before)", ok);

    /* the editor: a RELOAD for the selected track only */
    set_engine_of(&trk[1], 0);
    sync_reload = 0;
    pc(1, 2); frame();
    ok = trk[1].preset == 2 && !sync_reload;
    pc(0, 2); frame();
    ok &= sync_reload;
    bad += check("  a RELOAD to the editor for the selected track's load, none for another's", ok);

    /* every engine: program n = the n-th sound PRESETS shows, then nothing */
    ok = 1;
    for (e = 0; e < NENGINES; e++) {
        if (!eng_ok(e) || e == ENGI_DRUM || !preset_shown(e))
            continue;
        set_engine_of(t, e);
        for (n = 0, last = -1; n < preset_shown(e); n++) {
            pc(0, n); frame();
            ok &= t->eng_req == e && (int32_t)t->preset > last && preset_orig(ENGINES[e], t->preset) == t->preset;
            last = t->preset;
        }
        was = *t;
        pc(0, n); frame(); pc(0, 127); frame();
        ok &= !memcmp(was.p, t->p, sizeof was.p) && t->preset == was.preset && t->eng_req == e;
    }
    bad += check("  every engine: 0.. its presets in PRESETS' order (no alias twice); past the last ignored", ok);
    set_engine_of(t, ENGI_SAMPLE);
    pc(0, 1); frame();
    ok = str_eq(ENGINES[ENGI_SAMPLE]->presets[t->preset].name, "FLUTE");
    pc(0, 4); frame();
    ok &= t->eng_req == ENGI_SAMPLE && str_eq(ENGINES[ENGI_SAMPLE]->presets[t->preset].name, "FLUTE");
    bad += check("  SAMPLE: PC 1 is FLUTE (not PIANO's alias); PC 4 (once PERC) does not turn the track into DRUM", ok);

    /* DRUM: the kits as KIT steps through them */
    {
        const param_desc_t *d = param_desc_of(ENGI_DRUM, P_E0);
        track_t *dr = &trk[3];
        set_engine_of(dr, ENGI_DRUM);
        dr->p[P_E0] = 1;                                 /* (HAND, retired: plays 66) */
        ok = 1;
        for (n = 0, last = -1;; n++) {
            was = *dr;
            pc(3, n); frame();
            if (!memcmp(was.p, dr->p, sizeof was.p))
                break;
            ok &= dr->p[P_E0] > last && enum_orig(d, dr->p[P_E0]) == dr->p[P_E0] && dr->preset == was.preset;
            for (k = 0; k < P_COUNT; k++)
                ok &= k == P_E0 || dr->p[k] == was.p[k];
            last = dr->p[P_E0];
        }
        ok &= n == 9u && last == d->max;                 /* (1.5.6, #216: DEEP TIGHT PERC 6..8) */
        pc(3, DK_COUNT + 2u); frame();
        ok &= dr->p[P_E0] == last;
        bad += check("  DRUM: 0..8 the nine kits (STD 80 10 66 55 77 DEEP TIGHT PERC; HAND CYM H+CYM skipped), only KIT; 9.. ignored", ok);
    }

    /* FM6: its presets, then the bank's voices */
    {
        track_t *f = &trk[1];
        uint8_t v[FP_SIZE + 1u];
        set_engine_of(f, ENGI_FM6);
        pc(1, 4); frame();
        ok = f->preset == 4 && f->p[P_E7] == 4 && fm6_slot[1] == 4u && f->p[P_E6] == 30;   /* PAD: F5, DTUN 30 */
        bad += check("  FM6: 0..7 its presets (PC 4: PAD, SLOT F5, its DTUN)", ok);
        pc(1, 8); frame();
        ok = f->p[P_E7] == 4 && fm6_slot[1] == 4u;
        fm6_bank_used = 1u | 1u << 5;
        fm6_bank_read = pc_bank_read;
        pc(1, 8); frame();
        fm6_unpack(FM6_FACTORY[2], v);
        ok &= f->p[P_E7] == (int16_t)(FM6_OWN + 1u) && fm6_slot[1] == FM6_OWN + 1u && pc_bank_k == 0u &&
              !memcmp(v, fm6_patch[1], FP_SIZE) && f->p[P_E6] == 30 && f->preset == 4;
        pc(1, 9); frame();
        ok &= f->p[P_E7] == (int16_t)(FM6_OWN + 1u);
        pc(1, 13); frame();
        ok &= f->p[P_E7] == (int16_t)(FM6_OWN + 6u) && pc_bank_k == 5u;
        pc(1, 8u + FM6_NBANK); frame();
        ok &= f->p[P_E7] == (int16_t)(FM6_OWN + 6u);
        pc(1, 0); frame();
        ok &= f->p[P_E7] == 0 && fm6_slot[1] == 0u && f->p[P_E6] == 0;
        fm6_bank_used = 0;
        fm6_bank_read = 0;
        bad += check("  FM6: 8.. the voice bank B1..B32 through SLOT (the rest stays), an empty or no bank ignored", ok);
    }

    /* ROUT */
    midi_test_reset();
    set_engine_of(&trk[0], 0); set_engine_of(&trk[1], 0); set_engine_of(&trk[2], 0);
    pc(4, 3); pc(9, 3);
    ok = !ui.mpc[0] && !ui.mpc[1] && !ui.mpc[2] && !ui.mpc[3];
    frame();
    ok &= trk[0].preset == 0;
    bad += check("  ROUT CH1-4: a PC on channels 5..16 is ignored", ok);
    song.g[G_ROUTE] = 1;
    song.sel = 2;
    pc(9, 3); frame();
    ok = trk[2].preset == 3 && trk[0].preset == 0;
    song.g[G_ROUTE] = 2;
    song.sel = 0;
    events_block(CTL);
    pc(5, 1); pc(0, 2); frame();
    ok &= trk[1].preset == 1 && trk[0].preset == 0;
    song.g[G_ROUTE] = 0;
    events_block(CTL);
    bad += check("  ROUT SEL: any channel the selected track; CH5-8: channel 6 track 2, channel 1 ignored", ok);

    /* TRS: one data byte, running status */
    um_byte(0xC1); um_byte(2); events_block(CTL);
    ok = ui.mpc[1] == (0x80u | 2u);
    frame();
    ok &= trk[1].preset == 2;
    um_byte(3); events_block(CTL); frame();
    ok &= trk[1].preset == 3;
    bad += check("  TRS MIDI IN: a PC (one data byte) and the next under running status", ok);

    /* MIDI LEARN waiting for a CC: a PC is no CC */
    ml_arm = 1;
    pc(0, 2);
    ok = !ml_heard && ui.mpc[0] == (0x80u | 2u);
    ml_arm = 0;
    frame();
    ok &= trk[0].preset == 2;
    bad += check("  MIDI LEARN waiting: a PC is not taken for a CC, it loads", ok);
    return bad;
}
/* a voice of track t playing note (NULL: none) */
static voice_t *voice_of(track_t *t, uint32_t note)
{
    uint32_t i;
    for (i = 0; i < NVOICE; i++)
        if (t->v[i].active && t->v[i].note == note)
            return &t->v[i];
    return NULL;
}
/* a voice's matrix modulation from a neutral start (mod.c mod_voice) */
static vmod_t mpe_mod(track_t *t, voice_t *v)
{
    vmod_t m;
    memset(&m, 0, sizeof m);
    m.amp1 = 32767;
    m.pitch16 = 60 * 16;
    m.inc = pitch_inc(m.pitch16);
    mod_begin(t);
    if (MOD(t).on)
        mod_voice(t, v, &m, 0);
    mod_end(t);
    return m;
}
/* MPE expression (Seaboard 5D) in the matrix: PRES, SLIDE, LIFT per note, from each note's own channel; a slot on
 * PRES / SLIDE takes that gesture from its fixed route (mpe_own); LIFT is a note-off's release velocity */
static int mpe_expr_test(void)
{
    int bad = 0, ok;
    track_t *t = &trk[0];
    voice_t *a, *b;
    vmod_t ma, mb;
    midi_test_reset();
    t->eng_req = t->engine = 0u;
    t->p[P_VOICE] = V_POLY;
    song.g[G_ROUTE] = ROUTE_MPE;
    events_block(CTL);
    queued(0x91, 60, 100, 1); queued(0x92, 64, 100, 1);
    a = voice_of(t, 60); b = voice_of(t, 64);
    ok = a && b && a->mch == 1u && b->mch == 2u && N_MSRC[MS_PRES][0] == 'P' && str_eq(N_MSRC[MS_SLIDE], "SLIDE") &&
         str_eq(N_MSRC[MS_LIFT], "LIFT") && NELEM(N_MSRC) == MS_N;
    bad += check("MPE expression: two notes on two member channels; the matrix lists PRES SLIDE LIFT", ok);
    if (!ok)
        return bad;

    /* no slot: the gestures keep their default expression (voice.c mpe_expr, Equator-like) */
    memset(&t->p[P_M1SRC], 0, 12 * sizeof t->p[0]);
    mpe_mod(t, a);
    bad += check("MPE expression: without a PRES / SLIDE / LIFT slot each keeps its default (mpe_own 0)", mpe_own[0] == 0u);
    {
        vmod_t m0, m1;
        voice_t k = *a;
        memset(&m0, 0, sizeof m0);
        m0.amp1 = 32767;
        k.mvel = 0;
        m1 = m0; mpe_expr(&k, &m1, 0, 0);                 /* nothing struck, pressed, slid or lifted: quieter */
        ok = m1.cutoff == 0 && m1.amp1 > 12000 && m1.amp1 < 12600 && k.env_out == m1.amp1;
        queued(0xD1, 127, 0, 1);
        m1 = m0; mpe_expr(&k, &m1, 0, 0);                 /* PRES full: the whole level, brighter */
        ok &= m1.amp1 > 32600 && m1.cutoff == (127 * 258 * MPE_PRES_CUT) >> 7;
        m1 = m0; mpe_expr(&k, &m1, MPE_OWN_PRES, 0);      /* a PRES slot: none of it here */
        ok &= m1.amp1 == 32767 && m1.cutoff == 0;
        queued(0xD1, 0, 0, 1);
        bad += check("MPE default: PRES -> AMP +40 and CUT +30 (unpressed 0.375 of the level, pressed whole and brighter); a PRES slot takes it", ok);
        k.mvel = 127;
        m1 = m0; mpe_expr(&k, &m1, MPE_OWN_PRES, 0);
        ok = m1.cutoff == (127 * 258 * MPE_STRIKE_CUT) >> 7;
        k.mvel = 0;
        bad += check("MPE default: STRIKE -> CUT +20 (a harder strike is brighter)", ok);
        queued(0xB1, 74, 127, 1);
        m1 = m0; mpe_expr(&k, &m1, MPE_OWN_PRES, 0);
        ok = m1.cutoff == (63 * 512 * MPE_SLIDE_CUT) >> 7;
        queued(0xB1, 74, 0, 1);
        m1 = m0; mpe_expr(&k, &m1, MPE_OWN_PRES, 0);
        ok &= m1.cutoff == (-64 * 512 * MPE_SLIDE_CUT) >> 7;
        m1 = m0; mpe_expr(&k, &m1, MPE_OWN_PRES | MPE_OWN_SLIDE, 0);
        ok &= m1.cutoff == 0;
        queued(0xB1, 74, 64, 1);
        bad += check("MPE default: SLIDE -> CUT +40 (up opens, down closes, centre none); a SLIDE slot takes it", ok);
        midi_ch[1].lift = 100;
        m1 = m0; mpe_expr(&k, &m1, MPE_OWN_PRES, 0);
        ok = m1.cutoff == (100 * 258 * MPE_LIFT_CUT) >> 7 && m1.cutoff < 0;
        m1 = m0; mpe_expr(&k, &m1, MPE_OWN_PRES | MPE_OWN_LIFT, 0);
        ok &= m1.cutoff == 0;
        midi_ch[1].lift = 0;
        bad += check("MPE default: LIFT -> CUT -30 (a fast lift darkens the release); a LIFT slot takes it", ok);
    }
    {   /* STRIKE plays the attack of an MPE voice's envelope; the sustain and the release as set */
        voice_t k = *a, n;
        int32_t d1, d32, d127, i, plain;
        t->p[P_ATK] = 60; t->p[P_DEC] = 40; t->p[P_SUS] = 64; t->p[P_REL] = 60;
        esync_coef(t);
        k.stage = 1; k.env = 0; k.mvel = 127; env_tick(t, &k); d127 = k.env;
        k.stage = 1; k.env = 0; k.mvel = 32; env_tick(t, &k); d32 = k.env;
        k.stage = 1; k.env = 0; k.mvel = 1; env_tick(t, &k); d1 = k.env;
        n = k; n.mch = VOICE_MCH_NONE; n.stage = 1; n.env = 0; n.mvel = 127; env_tick(t, &n);
        ok = d32 == (int32_t)T_ESYNC(t)[0] && d127 > d32 * 197 / 100 && d127 < d32 * 201 / 100 &&
             d1 > d32 * 66 / 100 && d1 < d32 * 69 / 100 && n.env == d32;
        queued(0xD1, 0, 0, 1);
        k.stage = 2; k.env = 1 << 24;                  /* the sustain: SUS whatever the pressure */
        for (i = 0; i < 6000; i++) env_tick(t, &k);
        ok &= k.env > (64 << 17) - (1 << 12) && k.env < (64 << 17) + (1 << 12);
        n = k; n.mch = VOICE_MCH_NONE; n.stage = 3; n.env = 1 << 23; env_tick(t, &n); plain = n.env;
        k.stage = 3; k.env = 1 << 23; midi_ch[1].lift = 127; env_tick(t, &k);
        ok &= k.env == plain;                          /* the release: REL whatever the lift */
        midi_ch[1].lift = 0;
        bad += check("MPE default: STRIKE sets the attack (velocity 127 twice as fast as ATK, 32 as set, 1 two thirds); sustain and release as set", ok);
    }

    /* PRES -> AMP 64: each note's own pressure is its gain (one pressed fully, the other not at all) */
    t->p[P_M1SRC] = MS_PRES; t->p[P_M1DST] = MD_AMP; t->p[P_M1AMT] = 64;
    queued(0xD1, 127, 0, 1); queued(0xD2, 0, 0, 1);
    ma = mpe_mod(t, a); mb = mpe_mod(t, b);
    ok = mpe_own[0] == MPE_OWN_PRES && ma.amp1 > 32000 && mb.amp1 == 0;
    queued(0xD1, 64, 0, 1);
    ma = mpe_mod(t, a);
    ok &= ma.amp1 > 15000 && ma.amp1 < 17500;
    bad += check("MPE expression: PRES -> AMP, per note: each note's own pressure sets its level (127 full, 0 silent, 64 half)", ok);

    /* the same gesture to a second destination: PRES -> CUT too (louder AND brighter as you press) */
    t->p[P_M2SRC] = MS_PRES; t->p[P_M2DST] = MD_CUT; t->p[P_M2AMT] = 63;
    ma = mpe_mod(t, a); mb = mpe_mod(t, b);
    ok = ma.cutoff > 0 && mb.cutoff == 0 && ma.amp1 > 15000 && mb.amp1 == 0;
    bad += check("MPE expression: one gesture drives several destinations, each with its own AMT (PRES -> AMP and -> CUT)", ok);

    /* SLIDE -> SHP, bipolar around CC74 64: up opens, down closes, the centre leaves it; takes SLIDE's fixed route */
    t->p[P_M3SRC] = MS_SLIDE; t->p[P_M3DST] = MD_SHP; t->p[P_M3AMT] = 63;
    queued(0xB1, 74, 127, 1); queued(0xB2, 74, 0, 1);
    ma = mpe_mod(t, a); mb = mpe_mod(t, b);
    ok = mpe_own[0] == (MPE_OWN_PRES | MPE_OWN_SLIDE) && ma.shape > 0 && mb.shape < 0;
    queued(0xB2, 74, 64, 1);
    mb = mpe_mod(t, b);
    ok &= mb.shape == 0;
    bad += check("MPE expression: SLIDE (CC74) per note, bipolar around 64 (up +, down -, centre 0); a SLIDE slot takes its fixed route", ok);

    /* LIFT: 0 while the note is held, its note-off's release velocity after; a note-on of velocity 0: 64 */
    ok = mod_mpe(t, a, MS_LIFT) == 0;
    queued(0x81, 60, 100, 1);
    ok &= midi_ch[1].lift == 100u && mod_mpe(t, a, MS_LIFT) == 100 * 258;
    queued(0x91, 62, 90, 1);
    ok &= midi_ch[1].lift == 0u;
    queued(0x91, 62, 0, 1);
    ok &= midi_ch[1].lift == 64u;
    bad += check("MPE expression: LIFT is 0 while a note sounds, its release velocity after (a note-on at 0: 64)", ok);

    /* a note not from MPE: PRES the part's aftertouch, SLIDE the centre, LIFT 0 */
    {
        voice_t k = *b;
        k.mch = VOICE_MCH_NONE;
        t->at = 50;
        ok = mod_mpe(t, &k, MS_PRES) == 50 * 258 && mod_mpe(t, &k, MS_SLIDE) == 0 && mod_mpe(t, &k, MS_LIFT) == 0;
        t->at = 0;
        bad += check("MPE expression: a note not from MPE takes the part's AT as PRES, SLIDE centred, LIFT 0", ok);
    }
    {   /* a Seaboard's stream into the ring: bend / pressure / CC74 for five fingers, never drained, the notes kept */
        uint32_t i, f, w0, n;
        mi_r = mi_w = 0; midi_in_overflow = 0;
        for (f = 0; f < 5u; f++)
            midi_enqueue((0x9u) | (0x91u + f) << 8 | (60u + f) << 16 | 100u << 24, 1);
        for (i = 0; i < 400u; i++)
            for (f = 0; f < 5u; f++) {
                midi_enqueue(0xEu | (0xE1u + f) << 8 | (i & 127u) << 16 | 64u << 24, 1);
                midi_enqueue(0xDu | (0xD1u + f) << 8 | (i & 127u) << 16, 1);
                midi_enqueue(0xBu | (0xB1u + f) << 8 | 74u << 16 | (i & 127u) << 24, 1);
            }
        w0 = mi_w - mi_r;
        ok = !midi_in_overflow && w0 < MQ;
        for (n = 0, i = mi_r; i != mi_w; i++)          /* the five notes still first, in order */
            n += ((midi_in_q[i % MQ] >> 8) & 0xF0u) == 0x90u;
        ok &= n == 5u && ((midi_in_q[mi_r % MQ] >> 16) & 0x7Fu) == 60u;
        for (f = 0; f < 5u; f++) {                     /* each stream's latest value is there */
            uint32_t seen = 0;
            for (i = mi_r; i != mi_w; i++) {
                uint32_t q = midi_in_q[i % MQ];
                seen |= q == (0xEu | (0xE1u + f) << 8 | (399u & 127u) << 16 | 64u << 24);
            }
            ok &= seen;
        }
        midi_enqueue(0x8u | 0x81u << 8 | 60u << 16, 1);   /* a note-off: kept after them */
        midi_enqueue(0xEu | 0xE1u << 8 | 5u << 16 | 64u << 24, 1);
        ok &= ((midi_in_q[(mi_w - 1u) % MQ] >> 8) & 0xFFu) == 0xE1u && ((midi_in_q[(mi_w - 2u) % MQ] >> 8) & 0xFFu) == 0x81u;
        bad += check("MIDI in: an MPE controller's stream (5 fingers x bend / pressure / CC74) never overflows the ring; latest values kept, notes in order", ok);
        mi_r = mi_w; midi_in_overflow = 0;
    }
    memset(&t->p[P_M1SRC], 0, 12 * sizeof t->p[0]);
    mpe_mod(t, a);
    return bad;
}
/* MPE fork: the Seaboard records into the sequencer as the keys do: the MPE part armed and playing, a member channel's
 * note goes into the step with its velocity, while it still sounds on its own tagged voice; not armed, nothing */
static int step_has(const track_t *t, uint32_t note, uint32_t *at)
{
    uint32_t i, k;
    for (i = 0; i < 64u; i++)
        for (k = 0; k < t->step[i].n && k < 4u; k++)
            if (t->step[i].time == ST_NOTE && t->step[i].note[k] == note) {
                if (at) *at = i;
                return 1;
            }
    return 0;
}
static int mpe_rec_test(void)
{
    int bad = 0, ok;
    uint32_t i, at = 99;
    track_t *t = &trk[0];
    voice_t *v;
    midi_test_reset();
    t->eng_req = t->engine = 0u;
    t->p[P_VOICE] = V_POLY;
    t->p[P_AMODE] = 0;
    for (i = 0; i < 64u; i++)
        step_clear(&t->step[i]);
    song.g[G_ROUTE] = ROUTE_MPE;
    song.sel = 0;
    song.rec = 1; seq_start(); events_block(CTL);
    queued(0x92, 67, 90, 1);                           /* a Seaboard note on channel 3 */
    v = voice_of(t, 67);
#if FELUCCA_ROLL                                       /* ARBI MPE 1: MPE mode records into the piano roll (roll_test.c) */
    ok = !step_has(t, 67, &at) && v && v->mch == 2u;
    queued(0x82, 67, 40, 1);
    ok &= !gate_note(t, 67) && roll.h.n == 1u && roll.note[0].note == 67u && roll.note[0].lift == 40u;
    bad += check("MPE: armed and playing, a Seaboard note records into the piano roll, not the steps, and still sounds on its own voice", ok);
#else
    ok = step_has(t, 67, &at) && at < 2u && v && v->mch == 2u;
    queued(0x82, 67, 40, 1);
    ok &= !gate_note(t, 67);
    bad += check("MPE: armed and playing, a Seaboard note records into the step (with its velocity) and still sounds on its own voice", ok);
#endif
    seq_stop(); events_block(CTL);
    song.rec = 0;
    for (i = 0; i < 64u; i++)
        step_clear(&t->step[i]);
    seq_start(); events_block(CTL);
    queued(0x93, 69, 90, 1);
    ok = !step_has(t, 69, 0) && voice_of(t, 69);
    queued(0x83, 69, 0, 1);
    seq_stop(); events_block(CTL);
    bad += check("MPE: not armed, a Seaboard note only plays", ok);

    /* MPE fork, GLO > REC MODE: CC ONLY writes no note; REPLACE clears the steps the play head enters */
    for (i = 0; i < 64u; i++)
        step_clear(&t->step[i]);
    rec_mode = RM_CC;
    song.rec = 1; seq_start(); events_block(CTL);
    queued(0x92, 67, 90, 1);
    ok = !step_has(t, 67, 0) && voice_of(t, 67);
    queued(0x82, 67, 0, 1);
    seq_stop(); events_block(CTL);
    t->step[5].note[0] = 50; t->step[5].n = 1; t->step[5].time = ST_NOTE;
    rec_mode = RM_REPLACE;
    seq_start();
    t->seq_idx = 5;                                    /* (the play head entering step 5, armed: seq.c seq_enter) */
    seq_enter(t, 0, 16);
    ok &= !step_on(&t->step[5]);
    seq_stop(); events_block(CTL);
    song.rec = 0;
    rec_mode = RM_OVERDUB;
    bad += check("MPE: REC MODE CC ONLY writes no note; REPLACE clears the steps it passes while armed", ok);

    /* MPE fork, REC MODE PERF: one pass from step 1; back on step 1 REC is off and the loop plays on */
    rec_mode = RM_PERF;
    song.rec = 1; seq_start();
    t->seq_idx = 0; seq_enter(t, 1, 16);               /* (PLAY: step 1) */
    ok = (song.rec & 1u) && !perf_end;
    for (i = 1; i < 16u; i++) {
        t->seq_idx = (uint16_t)i;
        seq_enter(t, 0, 16);
    }
    ok &= (song.rec & 1u) != 0;                        /* (the last step: still armed) */
    t->seq_idx = 0; seq_enter(t, 0, 16);
    ok &= !(song.rec & 1u) && perf_end && song.playing;
    perf_end = 0;
    seq_stop(); events_block(CTL);
    rec_mode = RM_OVERDUB;
    song.rec = 0;
    bad += check("MPE: REC MODE PERF: one pass, at the last step REC disarms and the loop plays on", ok);

    /* MPE fork, EDIT > GESTURES: GLIDE OFF bends nothing; SLIDE routed to a destination is a matrix term of its own (the
     * default cutoff off); SLIDE from another CC, PRESS as poly aftertouch or a CC */
    {
        voice_t *g;
        memset(mpe_rt, 0, sizeof mpe_rt);
        memset(mpe_ra, 0, sizeof mpe_ra);
        song.sel = 0;
        queued(0x92, 60, 100, 1);
        queued(0xE2, 0x00, 0x50, 1);                   /* (bend up) */
        g = voice_of(t, 60);
        ok = g && mpe_voice_bend_q8(g, 0u) > 0;
        mpe_rt[0][GEST_GLIDE] = GRT_OFF;
        ok &= g && mpe_voice_bend_q8(g, 0u) == 0;
        mpe_rt[0][GEST_GLIDE] = GRT_DEF;
        mpe_ra[0][GEST_GLIDE] = -50;                   /* (DEFAULT at 50 %: half the bend) */
        ok &= g && mpe_voice_bend_q8(g, 0u) > 0;
        mpe_ra[0][GEST_GLIDE] = 0;
        mpe_rt[0][GEST_SLIDE] = GRT_DST + MD_RATE;     /* SLIDE -> the LFO RATE (a per-block destination) */
        mpe_ra[0][GEST_SLIDE] = 32;
        ok &= mod_begin(t) && (mpe_own[0] & MPE_OWN_SLIDE) && !(mpe_own[0] & MPE_OWN_PRES);
        mod_end(t);
        mpe_rt[0][GEST_SLIDE] = GRT_DST + MD_CUT;      /* .. -> CUT: a per-voice term, MPE voices only */
        ok &= mod_begin(t) && MOD(t).nv == 1u && MOD(t).vsrc[0] == MS_SLIDE && MOD(t).vdst[0] == MD_CUT && (MOD(t).vmpe & 1u);
        mod_end(t);
        memset(mpe_rt, 0, sizeof mpe_rt);
        memset(mpe_ra, 0, sizeof mpe_ra);
        ok &= !mod_begin(t) && !mpe_own[0];            /* (all on DEFAULT, no slot: nothing, as before) */
        mpe_src_slide = 21u + 1u;                      /* SLIDE on CC21: CC74 no longer moves it */
        queued(0xB2, 21, 99, 1);
        ok &= midi_ch[2].cc74 == 99u;
        queued(0xB2, 74, 10, 1);
        ok &= midi_ch[2].cc74 == 99u;
        mpe_src_slide = 0;
        mpe_src_press = 1u;                            /* PRESS as poly aftertouch: channel pressure no longer does */
        queued(0xA2, 60, 77, 1);
        ok &= midi_ch[2].at == 77u;
        queued(0xD2, 5, 0, 1);
        ok &= midi_ch[2].at == 77u;
        mpe_src_press = 2u + 2u;                       /* .. as CC2 */
        queued(0xB2, 2, 33, 1);
        ok &= midi_ch[2].at == 33u;
        mpe_src_press = 0;
        queued(0x82, 60, 0, 1);
        bad += check("MPE: EDIT > GESTURES: GLIDE OFF / its share, SLIDE to a destination, SLIDE's CC, PRESS as poly AT or a CC", ok);
    }

    /* MPE fork: the Seaboard plays the selected track; a held note ends on the track it started on */
    {
        track_t *t3 = &trk[2];
        t3->eng_req = t3->engine = 0u;
        t3->p[P_VOICE] = V_POLY;
        t3->p[P_AMODE] = 0;
        song.sel = 2;
        queued(0x94, 64, 90, 1);
        ok = voice_of(t3, 64) && voice_of(t3, 64)->mch == 4u && !voice_of(t, 64);
        song.sel = 0;                                  /* SELECT moves on while the note is held */
        queued(0x84, 64, 0, 1);
        ok &= !gate_note(t3, 64);
        queued(0x94, 65, 90, 1);
        ok &= voice_of(t, 65) != 0;
        queued(0x84, 65, 0, 1);
        bad += check("MPE: the Seaboard follows the selected track; a held note ends where it started", ok);
    }

#if !FELUCCA_ROLL                                  /* (ARBI MPE 1: with the piano roll, no gesture lanes) */
    /* MPE fork, gest_lane.c: armed, the finger's GLIDE / PRESS / SLIDE written 4 times a step; played back, the step's
     * note starts on the track's play channel, which takes the samples as the sequencer passes them */
    for (i = 0; i < 64u; i++)
        step_clear(&t->step[i]);
    glane_clear(0);
    song.rec = 1; seq_start(); events_block(CTL);
    queued(0x92, 67, 90, 1);                           /* a finger on channel 3, bent up, pressed, slid */
    queued(0xE2, 0x00, 0x50, 1);                       /* (bend +2048) */
    queued(0xD2, 77, 0, 1);
    queued(0xB2, 74, 100, 1);
    t->seq_idx = 2; t->seq_pos = 0; glane_slot[0] = 0;
    glane_tick(t);
    ok = glane_any[0] && glane[0][8].bend == 2048 + GL_OFS && glane[0][8].at == 77 && glane[0][8].cc74 == 100;
    queued(0x82, 67, 40, 1);                           /* (let go with LIFT 40) */
    glane_slot[0] = 0; t->seq_pos = step_samples(t, div_samples((uint32_t)t->p[P_SDIV]), 2) / 2u;
    glane_tick(t);                                     /* (the finger up: its LIFT, once) */
    ok &= glane[0][10].bend != GL_EMPTY && glane[0][10].lift == 40 && glane[0][8].lift == 0;
    glane_slot[0] = 0; t->seq_pos = step_samples(t, div_samples((uint32_t)t->p[P_SDIV]), 2) * 3u / 4u;
    glane_tick(t);                                     /* (then nothing) */
    ok &= glane[0][11].bend == GL_EMPTY;
    seq_stop(); events_block(CTL);
    song.rec = 0;
    t->seq_idx = 2;
    ok &= glane_mch(t) == MCH_PLAY && midi_ch[MCH_PLAY].bend == 2048 && midi_ch[MCH_PLAY].at == 77 &&
          midi_ch[MCH_PLAY].cc74 == 100;
    t->seq_idx = 3;
    ok &= glane_mch(t) == VOICE_MCH_NONE;              /* (a step with no sample: a plain step note) */
    song.g[G_ROUTE] = 0; t->seq_idx = 2;
    ok &= glane_mch(t) == VOICE_MCH_NONE;              /* (not MPE mode: none) */
    song.g[G_ROUTE] = ROUTE_MPE;
    t->seq_idx = 2; t->seq_pos = step_samples(t, div_samples((uint32_t)t->p[P_SDIV]), 2) / 2u; glane_slot[0] = 0;
    song.playing = 1; glane_tick(t); song.playing = 0;
    ok &= midi_ch[MCH_PLAY].lift == 40;                /* (played back: the LIFT where it was let go) */
    bad += check("MPE: armed, the finger's GLIDE / PRESS / SLIDE / LIFT are recorded with the track and played back", ok);

    /* REC MODE DUB: a MOD WHEEL move on the master channel during the take goes with it too; played back there */
    glane_clear(0);
    rec_mode = RM_OVERDUB;
    t->mw = 0;
    song.rec = 1; seq_start(); events_block(CTL);
    t->seq_idx = 4; t->seq_pos = 0; glane_slot[0] = 0;
    glane_tick(t);                                     /* (the take's start: nothing moved yet) */
    ok = !(glane_cc[0][16].set);
    queued(0xB0, 1, 90, 1);                            /* CC1 on the master channel */
    t->seq_pos = step_samples(t, div_samples((uint32_t)t->p[P_SDIV]), 4) / 2u;
    glane_tick(t);
    ok &= (glane_cc[0][18].set & GC_MW) && glane_cc[0][18].mw == 90;
    seq_stop(); events_block(CTL);
    song.rec = 0;
    t->mw = 0;
    song.playing = 1; glane_slot[0] = 0; glane_tick(t); song.playing = 0;
    ok &= t->mw == 90;
    t->mw = 0;
    bad += check("MPE: REC MODE DUB: the MOD WHEEL / EXPRESSION / master pressure moved in a take are recorded and played", ok);
    glane_clear(0);
#endif
    return bad;
}
/* MPE's master channel (the one below BASE CH: MIDI CH1): the whole MPE part's. Its bend bends every note on top of
 * each note's own (2 st, or its RPN 0), its pressure is the part's AT, its pedal holds every member channel, the
 * Seaboard's faders (CC107 / 109 / 111) and XY pad (CC113 / 114) set E1..E3 and the engine's brightness / resonance;
 * its notes are ignored; with another MIDI IN nothing of this happens */
static int mpe_master_test(void)
{
    int bad = 0, ok;
    track_t *t = &trk[0];
    voice_t *a, *b;
    const param_desc_t *d;
    midi_test_reset();
    t->eng_req = t->engine = 0u;                       /* ANALOG: CC74 -> E5, CC71 -> E6 (MIDI_CC_ENG) */
    t->p[P_VOICE] = V_POLY;
    song.g[G_ROUTE] = ROUTE_MPE;
    events_block(CTL);
    queued(0x91, 60, 100, 1); queued(0x92, 64, 100, 1);
    a = voice_of(t, 60); b = voice_of(t, 64);
    if (!a || !b)
        return check("MPE master: two notes", 0);

    queued(0xE0, 127, 127, 1);                         /* the master's bend, full up: +2 st on every note */
    queued(0xE1, 127, 127, 1);                         /* and one note's own: +48 more on that one */
    ok = mpe_voice_bend_q8(b, 0u) == 2 * 256 && mpe_voice_bend_q8(a, 0u) == 50 * 256;
    queued(0xB0, 101, 0, 1); queued(0xB0, 100, 0, 1); queued(0xB0, 6, 12, 1);   /* the master's RPN 0: 12 st */
    ok &= mpe_voice_bend_q8(b, 0u) == 12 * 256 && mpe_voice_bend_q8(a, 0u) == 60 * 256 && !midi_ch[1].rpn;
    queued(0xE0, 0, 64, 1); queued(0xE1, 0, 64, 1);
    ok &= mpe_voice_bend_q8(a, 0u) == 0 && mpe_voice_bend_q8(b, 0u) == 0;
    bad += check("MPE master: its bend bends every note on top of each note's own (2 st, or its own RPN 0)", ok);

    queued(0xD0, 90, 0, 1);
    ok = t->at == 90 && midi_ch[1].at == 0 && !voice_of(t, 40);
    queued(0x90, 40, 100, 1);                          /* a note on the master: ignored */
    ok &= !voice_of(t, 40);
    bad += check("MPE master: its pressure is the part's AT (each note's own pressure untouched); its notes are ignored", ok);

    queued(0xB0, 64, 127, 1);                          /* the pedal: every member channel's notes held */
    queued(0x81, 60, 0, 1); queued(0x82, 64, 0, 1);
    ok = gate_note(t, 60) || voice_of(t, 60);
    queued(0xB0, 64, 0, 1);
    ok &= !gate_note(t, 60) && !gate_note(t, 64);
    bad += check("MPE master: its sustain pedal holds every member channel's notes", ok);

    queued(0xB0, 107, 127, 1); queued(0xB0, 109, 0, 1); queued(0xB0, 111, 127, 1);
    d = param_desc_of(eng_idx(t->eng_req), P_E0);
    ok = t->p[P_E0] == d->max;
    d = param_desc_of(eng_idx(t->eng_req), P_E0 + 1);
    ok &= t->p[P_E0 + 1] == d->min;
    d = param_desc_of(eng_idx(t->eng_req), P_E0 + 2);
    ok &= t->p[P_E0 + 2] == d->max;
    queued(0xB0, 113, 0, 1); queued(0xB0, 114, 127, 1);
    d = param_desc_of(eng_idx(t->eng_req), P_E0 + 4);
    ok &= t->p[P_E0 + 4] == d->min;
    d = param_desc_of(eng_idx(t->eng_req), P_E0 + 5);
    ok &= t->p[P_E0 + 5] == d->max;
    queued(0xB0, 7, 0, 1);                             /* the standard map too (CC7: LEVEL) */
    ok &= t->p[P_LEVEL] == TP[P_LEVEL].min;
    bad += check("MPE master: the faders (CC107 / 109 / 111) set E1..E3, the XY pad (CC113 / 114) brightness / resonance, the standard map works", ok);

    memset((void *)ui.mpc, 0, sizeof ui.mpc);
    pc(0, 5);                                          /* the Seaboard's Program Change, on the master channel */
    ok = ui.mpc[0] == (0x80u | 5u) && !ui.mpc[1] && !ui.mpc[2] && !ui.mpc[3];
    memset((void *)ui.mpc, 0, sizeof ui.mpc);
    bad += check("MPE master: its Program Change loads the MPE part's (track 1's) preset", ok);

    {                                                  /* another MIDI IN: CH1 is a part's, no fader defaults */
        int16_t e1;
        midi_test_reset();
        t->p[P_E0] = 3;
        e1 = t->p[P_E0];
        queued(0xB0, 107, 127, 1);
        ok = t->p[P_E0] == e1;
        bad += check("MPE master: with MIDI IN CH1-4, CC107 on channel 1 is not a fader default", ok);
    }
    return bad;
}
/* MPE fork, the gesture curves (core.h gest_curve): straight by default (as before); START a dead zone, MIDDLE the bend,
 * END the amount; a sound's own curve or GLOBAL's; GLIDE / SLIDE both ways from the centre, SLIDE as a V; STRIKE on the
 * notes' velocity; the curves reach the sound (PRES through mod_mpe) */
static int gest_test(void)
{
    int bad = 0, ok;
    int32_t y;
    memset(mpe_gest, 0, sizeof mpe_gest);
    memset(mpe_gest_glob, 0, sizeof mpe_gest_glob);
    ok = gest_curve(0, GEST_PRESS, 12345) == 12345 && gest_curve_bi(0, GEST_GLIDE, -20000) == -20000 && gest_vel(0, 77) == 77u;
    bad += check("gestures: straight by default, as before the curves", ok);

    gest_put(mpe_gest_glob, GEST_PRESS, GK_START, 10);  /* GLOBAL: a 20 % dead zone */
    ok = gest_curve(0, GEST_PRESS, 32767 / 10) == 0 && gest_curve(0, GEST_PRESS, 32767) >= 32700;
    y = gest_curve(0, GEST_PRESS, 32767 / 5 + (32767 - 32767 / 5) / 2);   /* half way after START: ~50 % */
    ok &= y > 15800 && y < 17000;
    mpe_gest[0][GEST_FLAGS] = 1u << GEST_PRESS;           /* the sound's own: straight again (its defaults) */
    ok &= gest_curve(0, GEST_PRESS, 32767 / 10) == 32767 / 10;
    gest_put(mpe_gest[0], GEST_PRESS, GK_P1, 30);        /* P1 60 % at a third: through it */
    y = gest_curve(0, GEST_PRESS, 32767 / 3);
    ok &= y > 19300 && y < 20000;
    gest_put(mpe_gest[0], GEST_PRESS, GK_P2, 40);        /* P2 80 % at two thirds */
    y = gest_curve(0, GEST_PRESS, 2 * 32767 / 3);
    ok &= y > 25900 && y < 26600;
    gest_put(mpe_gest[0], GEST_PRESS, GK_END, 25);       /* END 50 % */
    ok &= gest_curve(0, GEST_PRESS, 32767) > 16200 && gest_curve(0, GEST_PRESS, 32767) < 16600;
    bad += check("gestures: START a dead zone, P1 P2 END the output a third, two thirds, all the way; the sound's own or "
                 "GLOBAL's", ok);
    gest_put(mpe_gest[0], GEST_PRESS, GK_START, -10);   /* past the corner: no dead zone, the curve starts at 20 % */
    y = gest_curve(0, GEST_PRESS, 0);
    ok = y > 6400 && y < 6700 && gest_get(mpe_gest[0], GEST_PRESS, GK_START) == -10;
    gest_put(mpe_gest[0], GEST_PRESS, GK_START, 0);
    ok &= gest_curve(0, GEST_PRESS, 0) == 0;
    bad += check("gestures: START below 0: the curve starts that high (KNOB 1 up the left edge)", ok);

    mpe_gest[0][GEST_FLAGS] |= 1u << GEST_SLIDE;
    gest_put(mpe_gest[0], GEST_SLIDE, GK_START, 5);      /* a 10 % zone round the centre */
    ok = gest_curve_bi(0, GEST_SLIDE, 2000) == 0 && gest_curve_bi(0, GEST_SLIDE, -32768) <= -32700;
    mpe_gest[0][GEST_FLAGS] |= GEST_V;
    ok &= gest_curve_bi(0, GEST_SLIDE, -32768) >= 32700 && gest_curve_bi(0, GEST_SLIDE, 32767) >= 32700;
    bad += check("gestures: SLIDE both ways from the centre, a zone round it; as a V up both ways", ok);

    mpe_gest[0][GEST_FLAGS] |= 1u << GEST_STRIKE;
    gest_put(mpe_gest[0], GEST_STRIKE, GK_END, 25);
    ok = gest_vel(0, 127) >= 62u && gest_vel(0, 127) <= 65u && gest_vel(0, 1) >= 1u;
    {   /* a note in MPE mode plays it */
        voice_t *v;
        uint8_t keep[GEST_BYTES];
        memcpy(keep, mpe_gest[0], GEST_BYTES);
        midi_test_reset();                                 /* (it clears the sound: its curves too) */
        memcpy(mpe_gest[0], keep, GEST_BYTES);
        song.g[G_ROUTE] = ROUTE_MPE;
        trk[0].p[P_VOICE] = V_POLY;
        events_block(CTL);
        queued(0x91, 60, 127, 1);
        v = voice_of(&trk[0], 60);
        ok &= v && v->vel >= 62u && v->vel <= 65u;
        queued(0xD1, 127, 0, 1);                           /* PRES full: END 50 % (the sound's) */
        ok &= v && mod_mpe(&trk[0], v, MS_PRES) > 16000 && mod_mpe(&trk[0], v, MS_PRES) < 16700;
    }
    bad += check("gestures: STRIKE shapes the velocity an MPE note plays, PRES what the matrix gets", ok);
    memset(mpe_gest, 0, sizeof mpe_gest);
    memset(mpe_gest_glob, 0, sizeof mpe_gest_glob);
    return bad;
}
/* MPE mode (steps 2..6): the single lower zone (member channels mpe_base..15) is the MPE part, one voice per
 * note, tagged with its channel (voice_t.mch); bend / aftertouch / CC74 stay per channel and reach only that
 * channel's voices; RPN 0 sets the bend range; notes bypass chord / arp / record; the master channel (1) and
 * every channel outside the zone are ignored (midi_event drops them) */
static int mpe_test(void)
{
    int bad = 0, ok; uint32_t i;
    midi_test_reset();
    trk[0].eng_req = trk[0].engine = 0u;               /* a synth on the MPE part */
    trk[0].p[P_VOICE] = V_POLY;
    song.g[G_ROUTE] = ROUTE_MPE;
    events_block(CTL);

    /* routing: member channels sound the MPE part only; each voice is tagged with its channel; the master
     * channel (index 0, MIDI CH1) is outside the zone */
    queued(0x91, 60, 100, 1); queued(0x92, 62, 100, 1); queued(0x90, 40, 100, 1);
    ok = gate_note(&trk[0], 60) && gate_note(&trk[0], 62) && !gate_note(&trk[0], 40) &&
         !gate_note(&trk[1], 60) && !gate_note(&trk[2], 60) && midi_notes[1][60] == 1u && midi_notes[2][62] == 1u &&
         !midi_notes[0][40] && midi_owners[0] == 2u;
    for (i = 0; i < NVOICE; i++)
        if (trk[0].v[i].active)
            ok &= (trk[0].v[i].note == 60 ? trk[0].v[i].mch == 1u : trk[0].v[i].note == 62 ? trk[0].v[i].mch == 2u : 0);
    bad += check("MPE: notes on member channels sound the MPE part only, each voice tagged with its channel; CH1 / outsides are ignored", ok);

    /* a bend on ONE member channel bends only that channel's voices: the MPE default +48 st range (BEND RNG; a
     * Seaboard's), the other unchanged */
    queued(0xE1, 127, 127, 1);
    ok = midi_ch[1].bend == 8191 && midi_ch[2].bend == 0 && mpe_voice_bend_q8(&trk[0].v[0], 0u) == 48 * 256 &&
         mpe_voice_bend_q8(&trk[0].v[1], 0u) == 0 && mpe_bend == 48u;
    bad += check("MPE: a bend on one member channel bends only its own channel's voices (+48 st, the MPE default); the other note stays put", ok);

    /* RPN 0 sets that channel's bend range (12 st): the per-voice math follows, per channel */
    queued(0xB1, 101, 0, 1); queued(0xB1, 100, 0, 1); queued(0xB1, 6, 12, 1);
    ok = midi_ch[1].semis == 12 && midi_ch[1].rpn && mpe_voice_bend_q8(&trk[0].v[0], 0u) == 3072 && mpe_voice_bend_q8(&trk[0].v[1], 0u) == 0;
    bad += check("MPE: RPN 0 sets the channel's bend range (12 st), per channel, not shared", ok);

    /* MENU > MIDI > BEND RNG (T2 CHANNEL in MPE mode): every member channel's range, over their RPN 0; a later RPN 0
     * takes its channel again */
    {
        uint32_t v = menu_get(MI_TCH2);
        menu_put(MI_TCH2, 24);
        queued(0xE2, 127, 127, 1);
        ok = v == 48u && menu_n(MI_TCH2) == 97u && str_eq(menu_row_name(MI_TCH2), "BEND RNG") &&
             str_eq(menu_row_name(MI_TCH1), "BASE CH") && str_eq(menu_vname(MI_TCH2, 24), "24") &&
             mpe_bend == 24u && !midi_ch[1].rpn && mpe_voice_bend_q8(&trk[0].v[0], 0u) == 24 * 256 &&
             mpe_voice_bend_q8(&trk[0].v[1], 0u) == 24 * 256 && mch_get(1) != 24u;
        queued(0xB1, 101, 0, 1); queued(0xB1, 100, 0, 1); queued(0xB1, 6, 12, 1);
        ok &= mpe_voice_bend_q8(&trk[0].v[0], 0u) == 3072 && mpe_voice_bend_q8(&trk[0].v[1], 0u) == 24 * 256;
        menu_put(MI_TCH2, 200);                        /* (clamped to 96) */
        ok &= mpe_bend == 96u;
        menu_put(MI_TCH2, 48);
        queued(0xE2, 0, 64, 1);
        bad += check("MPE: BEND RNG (T2 CHANNEL's row in MPE mode) sets every member channel's range, a later RPN 0 its own again", ok);
    }

    /* aftertouch and CC74 timbre stay per channel; the part's matrix AT is not set in MPE mode */
    queued(0xD1, 77, 0, 1); queued(0xB1, 74, 90, 1);
    ok = midi_ch[1].at == 77 && midi_ch[1].cc74 == 90 && trk[0].at == 0 && midi_ch[2].at == 0 && midi_ch[2].cc74 == 64;
    bad += check("MPE: channel aftertouch and CC74 timbre are per channel; the part's matrix AT is untouched", ok);

    /* Reset All Controllers recentres bend and timbre on the channel, keeps its RPN range */
    queued(0xB1, 121, 0, 1);
    ok = midi_ch[1].bend == 0 && midi_ch[1].at == 0 && midi_ch[1].cc74 == 64 && midi_ch[1].semis == 12;
    bad += check("MPE: Reset All Controllers centres bend and timbre on the channel, keeps RPN", ok);

    /* MPE fork: ARP on: an MPE note goes to the arp with its channel; the arp's notes follow that finger */
    trk[0].p[P_AMODE] = 1;
    queued(0x93, 66, 100, 1);
    ok = trk[0].nheld == 1u && trk[0].held[0] == 66 && held_mch[0][0] == 3u && midi_notes[3][66] == 1u;
    events_block(CTL);
    {
        voice_t *v = voice_of(&trk[0], 66);
        ok &= trk[0].arp_note == 66 && v && v->mch == 3u;
    }
    queued(0x83, 66, 0, 1);
    events_block(CTL);
    ok &= !trk[0].nheld;
    trk[0].p[P_AMODE] = 0;
    bad += check("MPE: ARP on: the note goes to the arp with its channel, the arp's note on that finger's channel", ok);

    /* MPE fork: SCL: TRN moves the note, its release the moved one */
    trk[0].p[P_TRANS] = 2;
    queued(0x94, 70, 100, 1);
    {
        voice_t *v = voice_of(&trk[0], 72);
        ok = v && v->mch == 4u && !voice_of(&trk[0], 70);
    }
    queued(0x84, 70, 0, 1);
    ok &= !gate_note(&trk[0], 72);
    trk[0].p[P_TRANS] = 0;
    bad += check("MPE: SCL's TRN moves a Seaboard note (on its own channel), its release lets the moved one go", ok);

    /* a note-off releases only that channel's voice; the other channels' notes keep sounding */
    queued(0x81, 60, 0, 1);
    ok = !gate_note(&trk[0], 60) && gate_note(&trk[0], 62) && midi_notes[1][60] == 0;
    bad += check("MPE: a note-off releases only that channel's voice; the other channels keep sounding", ok);
    return bad + mpe_expr_test() + mpe_master_test() + mpe_rec_test() + gest_test();
}
/* ARBI: MPE 2ND (core.h mpe2_mode): LAYER plays each Seaboard note on a second track too (its channel on both, so its
 * finger's expression on both); SPLIT sends notes below SPLIT AT to the second track; a note-off releases both */
static int mpe2_test(void)
{
    int bad = 0, ok, i;
    midi_test_reset();
    for (i = 0; i < 2; i++) {
        trk[i].eng_req = trk[i].engine = 0u;
        trk[i].p[P_VOICE] = V_POLY;
    }
    song.sel = 0;
    song.g[G_ROUTE] = ROUTE_MPE;
    events_block(CTL);
    mpe2_mode = 2;                                    /* LAYER T2 */
    queued(0x91, 60, 100, 1);
    {
        voice_t *a = voice_of(&trk[0], 60), *b = voice_of(&trk[1], 60);
        ok = a && b && a->mch == 1u && b->mch == 1u && midi_notes[1][60] == (1u | 2u << 3);
    }
    queued(0x81, 60, 0, 1);
    ok &= !gate_note(&trk[0], 60) && !gate_note(&trk[1], 60) && midi_notes[1][60] == 0;
    bad += check("MPE 2ND LAYER: a note on the selected track and T2, its channel on both; its note-off releases both", ok);

    mpe2_mode = 6;                                    /* SPLIT T2 */
    mpe2_split = 60;
    queued(0x92, 48, 100, 1);
    queued(0x93, 72, 100, 1);
    ok = gate_note(&trk[1], 48) && !gate_note(&trk[0], 48) && gate_note(&trk[0], 72) && !gate_note(&trk[1], 72);
    mpe2_split = 40;                                  /* (moved while held: each ends where it started) */
    queued(0x82, 48, 0, 1);
    queued(0x83, 72, 0, 1);
    ok &= !gate_note(&trk[1], 48) && !gate_note(&trk[0], 72);
    bad += check("MPE 2ND SPLIT: below SPLIT AT on T2, the rest on the selected track; releases where they started", ok);

    mpe2_mode = 1;                                    /* LAYER T1 = the selected track: once */
    queued(0x94, 62, 100, 1);
    ok = midi_notes[4][62] == 1u && !gate_note(&trk[1], 62);
    queued(0x84, 62, 0, 1);
    bad += check("MPE 2ND LAYER on the selected track itself: the note once", ok && !gate_note(&trk[0], 62));
    mpe2_mode = 0;
    return bad;
}
/* ARBI, GLO > MIDI: IN ALL / USB / TRS (midi_in_ports), MPE ON / OFF on OCT+ / OCT-, the activity time per port */
static int midip_test(void)
{
    int bad = 0, ok; track_t *t = &trk[0];
    midi_test_reset(); midi_in_ports = 1u; fm1_ms = 500u;
    queued(0x90, 60, 100, 2);
    ok = !gate_note(t, 60) && midi_seen_ms[2] == 500u;
    queued(0x90, 62, 100, 1);
    ok &= gate_note(t, 62) && midi_seen_ms[1] == 500u;
    bad += check("GLO > MIDI IN USB: TRS notes ignored (seen: the TRS dot), USB played", ok);
    midi_test_reset(); midi_in_ports = 2u;
    queued(0x90, 60, 100, 1); queued(0x90, 64, 100, 2);
    bad += check("GLO > MIDI IN TRS: USB notes ignored, TRS played", !gate_note(t, 60) && gate_note(t, 64));
    midi_test_reset(); midi_in_ports = 0u;
    queued(0x90, 60, 100, 1); queued(0x91, 64, 100, 2);   /* (CH1-4: channel 2 is T2) */
    bad += check("GLO > MIDI IN ALL: both", gate_note(t, 60) && gate_note(&trk[1], 64));
    midi_test_reset(); song.g[G_ROUTE] = 3;
    go_title("MIDI");
    ok = cur_page()->graph == GR_MIDIP && cur_page()->fam == FAM_GLO;
    press(B_OCTUP); ok &= song.g[G_ROUTE] == ROUTE_MPE && msg_is("MPE ON");
    press(B_OCTUP); ok &= song.g[G_ROUTE] == ROUTE_MPE;
    press(B_OCTDN); ok &= song.g[G_ROUTE] == 3 && msg_is("MPE OFF");
    turn(EN_K1, 1); ok &= song.g[G_ROUTE] == ROUTE_MPE;
    turn(EN_K1, -1); ok &= song.g[G_ROUTE] == 3;
    turn(EN_K3, 1); ok &= midi_in_ports == 1u;
    turn(EN_K3, 1); ok &= midi_in_ports == 2u;
    turn(EN_K3, 1); ok &= midi_in_ports == 2u;
    midi_in_ports = 0;
    bad += check("GLO > MIDI: OCT+ MPE ON, OCT- MPE OFF (back to its routing), KNOB 1 the same, KNOB 3 IN ALL USB TRS", ok);
    midi_test_reset();
    return bad;
}
int main(void)
{
    int bad = controls_test() + sustain_test() + ownership_test() + clock_test(1) + clock_test(2) + clock_arp_and_boundaries() +
              arp_ext_stop_test() + usb_burst_test() + route_test() + route_block_test() + route_track_test() + follow_test() + cc_map_test() + learn_test() + mpe_test() + mpe2_test() + pc_test() + midip_test();
    printf("%s\n", bad ? "MIDI CONTROL/CLOCK TEST FAILED" : "MIDI control/clock integration tests passed"); return bad != 0;
}
