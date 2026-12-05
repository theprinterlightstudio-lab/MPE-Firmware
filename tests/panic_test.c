/* SPDX-License-Identifier: GPL-3.0-only
 * ARBI MPE 1: REC + HOME pressed together = PANIC (ui_input.c, seq.c panic_hard): every track's notes gone, the MIDI
 * IN notes forgotten, All Sound Off + All Notes Off on the 16 channels of the USB MIDI out, "PANIC" on the screen;
 * neither button does its own thing (no REC tap: recording not armed; no menu; the REC layer's hold does not clear
 * the track). Either order; REC alone and HOME alone keep their jobs. */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

static uint32_t sounding(void)
{
    uint32_t k, i, n = 0;
    for (k = 0; k < NTRK; k++)
        for (i = 0; i < NVOICE; i++)
            n += trk[k].v[i].active && trk[k].v[i].gate;
    return n;
}

static void notes_on(void)
{
    static int32_t o[2u * CTL];
    uint32_t b;
    for (b = 0; b < 300u; b++)                           /* (every track's engine switch at power-on done) */
        mix_block(o, CTL);
    trk_note_on(&trk[0], 60, 100, VOICE_MCH_NONE);
    trk_note_on(&trk[0], 64, 100, VOICE_MCH_NONE);
    trk_note_on(&trk[1], 48, 100, VOICE_MCH_NONE);
}

int main(void)
{
    int bad = 0, ok;
    uint32_t mo, k, cc120, cc123;
    setvbuf(stdout, NULL, _IONBF, 0);
    ui_power_on();
    song.playing = 0;
    usb.config = 1;

    notes_on();
    ok = sounding() >= 2u;                             /* (track 1 plays MONO: one voice) */
    mo = mo_w;
    btn_down(B_REC); btn_down(B_HOME); frame();          /* both at once */
    events_block(CTL);                                   /* (the sequencer's block takes the request) */
    cc120 = cc123 = 0;
    for (k = mo; k != mo_w; k++) {
        uint32_t p = midi_out_q[k % MQ];
        cc120 += (p & 0xF0FFu) == 0xB00Bu && ((p >> 16) & 0xFFu) == 120u;
        cc123 += (p & 0xF0FFu) == 0xB00Bu && ((p >> 16) & 0xFFu) == 123u;
    }
    bad += check("panic: REC + HOME together silences every track", ok && sounding() == 0u);
    bad += check("panic: All Sound Off and All Notes Off on all 16 channels of the MIDI out", cc120 == 16u && cc123 == 16u);
    bad += check("panic: \"PANIC\" on the screen", msg_is("PANIC"));
    frames(1200);                                        /* held on, past every hold time */
    btn_up(B_REC); btn_up(B_HOME); frame(); frames(100);
    bad += check("panic: no menu, recording not armed (neither button's own job)", !ui.menu && !song.rec);

    notes_on();
    btn_down(B_HOME); frame(); frame();                   /* the other order, a little apart */
    btn_down(B_REC); frame();
    events_block(CTL);
    btn_up(B_HOME); btn_up(B_REC); frame(); frames(100);
    bad += check("panic: HOME first, then REC: the same", sounding() == 0u && !ui.menu && !song.rec);

    notes_on();
    btn_down(B_REC); frame(); frames(160);               /* REC first, HOME a moment later (within its hold time) */
    btn_down(B_HOME); frame();
    ok = msg_is("PANIC");
    events_block(CTL);
    frames(1200);
    btn_up(B_REC); btn_up(B_HOME); frame(); frames(100);
    bad += check("panic: REC first, then HOME: panic, not the REC layer's track clear", ok && sounding() == 0u &&
                 !msg_is("NOTHING TO CLEAR") && !ui.menu && !song.rec);

    press(B_REC);
    bad += check("panic: REC alone still arms recording", song.rec != 0u);
    press(B_REC);
    hold(B_HOME);
    bad += check("panic: HOME held alone still opens the menu", ui.menu != 0u);
    return bad ? 1 : 0;
}
