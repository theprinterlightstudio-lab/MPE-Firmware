/* SPDX-License-Identifier: GPL-3.0-only */
/* ARBI MPE 1: GLO > MIDI, GLO's first page: MPE ON / OFF (OCT+ ON, OCT- OFF, or KNOB 1), what MIDI IN does with what comes
 * in (MPE: the bend range; else the routing, CH1-4 .. TRACK), which MIDI IN it listens to (USB + TRS, USB, TRS), the clock.
 * The panel shows the connections: MIDI IN USB and TRS with a dot lit as messages come in, MIDI OUT (USB), USB AUDIO
 * (FELUCCA_UAC: the FM-1's output to the computer), Bluetooth (FELUCCA_BT builds: GLO > BT; else through FM Buddy).
 * Included by ui_graph.c (after ui_roll.c); drawn by ui_draw.c (mp_cols), turned by ui_input.c (mp_knob, mp_oct). */
#if defined(FELUCCA_UART) && FELUCCA_UART               /* (host tests include the UI without felucca.c: TRS as in the build) */
#define MP_TRS 1
#elif defined(FELUCCA_UART)
#define MP_TRS 0
#else
#define MP_TRS 1
#endif
#if defined(FELUCCA_BT) && FELUCCA_BT
#define MP_BT 1
#else
#define MP_BT 0
#endif
static void draw_column(uint32_t c, const char *label, const char *val, const char *unit, uint16_t vc, int32_t ratio,
                        uint32_t icon);                 /* (ui_draw.c; a FELUCCA_ROLL=0 build has no ui_roll.c to declare it) */
#if defined(FELUCCA_USB_HOST) && FELUCCA_USB_HOST
/* IN = HOST (midi_in_ports 3): the FM-1's USB port becomes the host of a USB-MIDI controller plugged straight in (the
 * Seaboard), usb_host.c; TRS still listens. Never saved (settings_persist.c keeps % 3: ALL), so every power-on starts
 * as a USB device and the computer, the editor and the updaters always find the FM-1. Turning IN away from HOST gives
 * the port back to the computer at once. */
#define MP_NPORT 4
static void usb_host_switch(uint32_t on);              /* (usb_host.c) */
#else
#define MP_NPORT 3
#endif
static const char *const MP_PORT[4] = {"ALL", "USB", "TRS", "HOST"};
static int mp_page(void) { return !ui.home && cur_page()->graph == GR_MIDIP; }
static int mp_on(void) { return song.g[G_ROUTE] == ROUTE_MPE; }
/* MPE ON (1) / OFF (0): OFF goes back to the routing it had (midip_route, CH1-4 the first time) */
static void mp_set(int on)
{
    if (on == mp_on())
        return;
    if (on)
        midip_route = (uint8_t)(song.g[G_ROUTE] < ROUTE_MPE ? song.g[G_ROUTE] : 0);
    song.g[G_ROUTE] = (int16_t)(on ? ROUTE_MPE : midip_route % ROUTE_MPE);   /* (seq.c events_block lets the old channels go) */
    ui_message(on ? "MPE ON" : "MPE OFF");
    str_cpy(ui.msg2, on ? "MIDI IN: MPE" : N_ROUTE[midip_route % ROUTE_MPE], sizeof ui.msg2);
    settings_later();
    ui.force = 1;
}
/* OCT+ / OCT- on GLO > MIDI: MPE ON / OFF; 1: taken */
static int mp_oct(uint32_t up)
{
    if (!mp_page())
        return 0;
    mp_set(up != 0u);
    return 1;
}
/* KNOB 1 MPE, 2 BEND (MPE) / ROUTE, 3 IN, 4 CLOCK; 1: taken */
static int mp_knob(uint32_t slot, int32_t steps)
{
    int32_t d = steps > 0 ? 1 : -1;
    if (!mp_page())
        return 0;
    if (slot == 0u)
        mp_set(steps > 0);
    else if (slot == 1u && mp_on())
        mpe_bend_set((uint32_t)clamp((int32_t)mpe_bend + accel(EN_K2, steps, 24), 0, (int32_t)MPE_BEND_MAX));
    else if (slot == 1u) {
        midip_route = (uint8_t)clamp((int32_t)song.g[G_ROUTE] + d, 0, ROUTE_MPE - 1);
        song.g[G_ROUTE] = midip_route;
    } else if (slot == 2u)
    {
        midi_in_ports = (uint8_t)clamp((int32_t)midi_in_ports + d, 0, MP_NPORT - 1);
#if MP_NPORT > 3
        usb_host_switch(midi_in_ports == 3u);
        if (midi_in_ports == 3u || (d < 0 && midi_in_ports == 2u))
            ui_message(midi_in_ports == 3u ? "USB HOST ON" : "USB HOST OFF");
#endif
    }
    else
        song.g[G_CLOCK] = (int16_t)clamp((int32_t)song.g[G_CLOCK] + d, 0, 2);
    settings_later();
    ui.force = 1;
    return 1;
}
static int mp_cols(void)                              /* 1: the page's cards drawn */
{
    char b[8];
    if (!mp_page())
        return 0;
    draw_column(0, "MPE", mp_on() ? "ON" : "OFF", "", mp_on() ? VAL(0u) : T_DIM, mp_on() ? 1000 : 0, ICON_NONE);
    if (mp_on()) {
        fmt_int(b, mpe_bend);
        draw_column(1, "BEND", b, "ST", VAL(1u), (int32_t)mpe_bend * 1000 / (int32_t)MPE_BEND_MAX, ICON_NONE);
    } else
        draw_column(1, "ROUTE", N_ROUTE[song.g[G_ROUTE] % ROUTE_MPE], "", VAL(1u), (int32_t)song.g[G_ROUTE] * 200, ICON_NONE);
    draw_column(2, "IN", MP_PORT[midi_in_ports % MP_NPORT], "", VAL(2u), (int32_t)midi_in_ports * 1000 / (MP_NPORT - 1),
                ICON_NONE);
    draw_column(3, "CLOCK", N_CLOCK[song.g[G_CLOCK] % 3], "", song.g[G_CLOCK] ? VAL(3u) : T_DIM, (int32_t)song.g[G_CLOCK] * 500,
                ICON_NONE);
    return 1;
}
static int mp_live(uint32_t src) { return fm1_ms - midi_seen_ms[src] < 250u && midi_seen_ms[src]; }
static uint32_t mp_sig(void)                          /* (the dots light and go out: the panel again) */
{
    return (uint32_t)mp_live(1) | (uint32_t)mp_live(2) << 1 | (uint32_t)midi_in_ports << 2 | (uint32_t)mp_on() << 4;
}
/* a row at x: its name, a dot at dx (dot < 0: none) lit by activity, its state after it (on: bright) */
static void mp_row(int32_t x, int32_t y, int32_t dx, const char *name, const char *state, int on, int dot)
{
    cv_text(x, y, &AF_S, name, T_MID);
    if (dot >= 0)
        cv_rect(x + dx, y + AF_S.h / 2 - 3, 7, 7, dot ? T_ACCENT : T_RAISE);
    cv_text(x + dx + (dot >= 0 ? 12 : 0), y, &AF_S, state, on ? T_TEXT : T_DIM);
}
static const char *mp_in(int port)                    /* MIDI IN's state: MPE, ON, OFF (USB: HOST) */
{
    return !port ? "OFF" : port > 1 ? "HOST" : mp_on() ? "MPE" : "ON";
}
/* the panel: MIDI IN USB / TRS (their dots), MIDI OUT, USB AUDIO, BLUETOOTH; MENU > LARGE / BANNER's strip
 * (62 px): three lines, two columns */
static void graph_midip(void)
{
    int32_t h = (int32_t)graph_h(), y = 4, dy;
    int usb = midi_in_ports != 2u ? 1 + (midi_in_ports == 3u) : 0, trs = midi_in_ports != 1u && MP_TRS;
    if (h < 90) {
        dy = (h - 8 - AF_S.h) / 2;
        mp_row(10, y, 62, "USB IN", mp_in(usb), usb, usb ? mp_live(1) : 0);
        mp_row(124, y, 62, "TRS IN", MP_TRS ? mp_in(trs) : "NONE", trs, trs ? mp_live(2) : 0);
        mp_row(10, y += dy, 62, "OUT", "USB", 1, -1);
        mp_row(124, y, 62, "AUDIO", FELUCCA_UAC ? "USB ON" : "OFF", FELUCCA_UAC, -1);
        mp_row(10, y += dy, 114, "BLUETOOTH", MP_BT ? "GLO > BT" : "VIA FM BUDDY", MP_BT, -1);
        return;
    }
    dy = (h - 8) / 5;
    mp_row(10, y, 108, "MIDI IN USB", mp_in(usb), usb, usb ? mp_live(1) : 0);
    mp_row(10, y += dy, 108, "MIDI IN TRS", MP_TRS ? mp_in(trs) : "NOT BUILT", trs, trs ? mp_live(2) : 0);
    mp_row(10, y += dy, 108, "MIDI OUT", "USB (SEQ, KEYS)", 1, -1);
    mp_row(10, y += dy, 108, "USB AUDIO", FELUCCA_UAC ? "ON (TO COMPUTER)" : "OFF", FELUCCA_UAC, -1);
    mp_row(10, y += dy, 108, "BLUETOOTH", MP_BT ? "GLO > BT" : "VIA FM BUDDY", MP_BT, -1);
}
