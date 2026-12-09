/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio)
 * Copyright (C) 2026 Adrien Tibi (Recursive Field Instruments)
 * Ported from Melodee; source revisions and MPL permission: see NOTICE. */
/* USB MIDI host on USB0 (FELUCCA_USB_HOST), included by usb.c after the SIE helpers and ep1_take.
 *
 * The port is either the computer-facing device (usb.c) or, when usb_host_switch(1) is called, the host of a class
 * compliant USB-MIDI controller, alone or behind a hub. The initial state is always device mode, so
 * the update paths always work. Switching happens in the main loop (usb_host_task); usb.up is 0 while the port is a host.
 *
 *   main loop (usb_host_task)   waits for a device, resets the bus, and enumerates it with blocking EP0 transfers
 *                         (hub: powers the ports, resets those with something on them, and tries each device
 *                         until one has a USB-MIDI streaming interface). Failed direct probes wait for unplug;
 *                         idle hubs are polled for downstream connection changes. The ISR does nothing until uh.run.
 *   TIMER5 (uh_poll)      once uh.run is 1 the SIE is the ISR's alone: optional IN and OUT endpoints share host
 *                         EP1 in separate directions. IN is asked for a packet (ReqPkt), read when RxPktRdy, and its channel / clock events
 *                         go to the same ring as USB and TRS MIDI (source 1). A stall or a run of errors sets
 *                         uh.fault; the main loop then resets the bus and looks for a device again.
 *
 * Register sequences follow the AC79 SDK's USB0 host code (usb_h_sie_init, usb_h_chirp_and_reset, usb0_h_ep_read,
 * usb_ctlXfer): EP0 data moves through ep0buf / EP0_CNT as in the device driver, the target is FADDR (USB0 has no
 * per-endpoint function address), RXMAXP is 0xFF as everywhere in this firmware. Not driven: VBUS (the port
 * needs outside power, e.g. a powered hub), low-speed devices. OUT drains the existing MIDI output queue only
 * after the target ACKs; no SysEx/editor traffic is sent to attached devices.
 * Host OUT has SIE-model coverage; physical validation of this port is pending: see docs/USB_HOST.md. */
#if FELUCCA_USB_HOST
#include "usb_host_desc.h"

enum { S_DEVCTL = 15, S_TXTYPE = 24, S_TXINTERVAL = 25, S_RXTYPE = 26, S_RXINTERVAL = 27 };
enum { UH_MSG_NONE, UH_MSG_ON, UH_MSG_OFF, UH_MSG_MIDI, UH_MSG_NOMIDI, UH_MSG_LOW, UH_MSG_LOST };
#define UH_FIRST_ADDR 1u
#define UH_MAX_ERRORS 16u
#if !defined(UH_COLD) && defined(__clang__)
#define UH_COLD __attribute__((minsize))   /* cold/small; noinline prevents XIP-growth inlining into main/ISR */
#define UH_NOINLINE __attribute__((noinline))
#elif !defined(UH_COLD)
#define UH_COLD
#define UH_NOINLINE
#endif

/* FELUCCA_USB_HOST_RAM: where the host's state and the configuration buffer live (default: .bss; a firmware with no
 * room there gives a section, e.g. fm1-base's PLAT_HIRAM; the CPU alone reads and writes them). FELUCCA_USB_HOST_RX_EP1:
 * the IN endpoint's DMA buffer is the device's EP1 OUT buffer (ep1rx, the same size and alignment: the device side
 * never runs while the port is a host, and usb_start points EP1 back at it) instead of a buffer of its own. */
#ifndef FELUCCA_USB_HOST_RAM
#define FELUCCA_USB_HOST_RAM
#endif
#if FELUCCA_USB_HOST_RX_EP1
#define uh_rx ep1rx
#else
static uint8_t uh_rx[64 + 4] __attribute__((aligned(4)));
#endif
static uint8_t uh_cfg[320] FELUCCA_USB_HOST_RAM;            /* a configuration, cut short if longer */
static struct {
    uint8_t want;                                       /* requested mode (main loop) */
    uint8_t on;                                         /* the port is a host */
    volatile uint8_t run;                               /* TIMER5 owns the active MIDI endpoints */
    volatile uint8_t fault;                             /* TIMER5 -> main loop: reset the bus and look again */
    uint8_t seen, next_addr, dev, tried;
    uint8_t hub_addr, hub_mps, hub_ports, hub_poll_port;
    uint8_t in_ep, out_mps, tx_count, tx_errors, line_idle;
    uint8_t msg;                                        /* one UH_MSG_* for the application */
    volatile uint8_t errors;
    uint32_t t_ms, retry_ms;
    uint32_t tx_ms, hub_poll_ms;
    volatile uint32_t pkts, events;
} uh FELUCCA_USB_HOST_RAM;

/* ARBI MPE 1: a keyboard on the host port (an SMK-37) plays like the FM-1's own keys: at the octave OCT- / OCT+ set
 * (song.octave), kept per note from its note-on so the note-off (and poly pressure) matches after OCT changes. In MPE
 * mode a plain keyboard plays on channel 1, the zone's master, whose notes are ignored: they go to the first member
 * channel instead, so the master's pitch bend (2 st, voice.c) and CC1 (the selected track's MODW) reach them. A
 * Seaboard's notes come on member channels and only get the octave. TIMER5 */
static int8_t uh_oct[128] FELUCCA_USB_HOST_RAM;
static uint32_t uh_shape(uint32_t p)
{
    const uint32_t st = p >> 8 & 0xF0u, n = p >> 16 & 127u, m = mpe_base_get();
    int32_t o;
    if (st != 0x80u && st != 0x90u && st != 0xA0u)
        return p;
    if (song.g[G_ROUTE] == ROUTE_MPE && m && (p >> 8 & 15u) == m - 1u)
        p = (p & ~0xF00u) | (m & 15u) << 8;
    if (st == 0x90u && (p >> 24 & 127u))
        uh_oct[n] = song.octave;
    o = (int32_t)n + 12 * uh_oct[n];
    return o < 0 || o > 127 ? 0u : (p & ~0x7F0000u) | (uint32_t)o << 16;
}

/* Debug step tracking removed for FM1 XIP budget (Step 1). */
enum { UHS_OFF, UHS_WAIT, UHS_SEEN, UHS_RESET, UHS_DESC8, UHS_ADDR, UHS_CFG9, UHS_CFG, UHS_HUB, UHS_HUBPWR, UHS_HUBPORT,
       UHS_SETCFG, UHS_SETIF, UHS_RUN, UHS_TRIED, UHS_LOW };
#define uhd_step(x) ((void)0)

/* (fm1-base 1.19.57) FELUCCA_USB_HOST_RELEASE: the BSP releases what a session's input holds itself. The poll
 * (uh_poll) notes each note on / off and each sustain pedal as it queues them; when the session ends (unplugged, a
 * fault, host mode off: uh_session_end) the main loop queues a note-off (velocity 0) for every note still held and a
 * pedal up for every pedal down, as the device's own input (USB, after what it sent before), a few at a time while the
 * ring has room for the other inputs. The application then needs no owner tracking of its own in its input path
 * (midi_usb_lost is still set). Not told apart: a note the keys or the TRS jack hold as well is let go too. */
#ifndef FELUCCA_USB_HOST_RELEASE
#define FELUCCA_USB_HOST_RELEASE 0
#endif
#ifndef FELUCCA_USB_HOST_HUB
#define FELUCCA_USB_HOST_HUB 0   /* single-level hub support; off saves XIP on tight FM1 builds */
#endif
#if FELUCCA_USB_HOST_RELEASE
#ifndef UH_LOCK
#define UH_LOCK() irq_save()                            /* (the main loop's queueing against the poll's) */
#define UH_UNLOCK(f) irq_restore(f)
#endif
#define UH_REL_N 65u                                    /* the 64 words of notes, then the pedals */
static struct {
    uint32_t held[16][4];                               /* note n of channel c: bit n & 31 of held[c][n >> 5] */
    uint16_t ped;                                       /* the sustain pedal down, a bit a channel */
    uint8_t ri;                                         /* the next word to let go (UH_REL_N: nothing pending) */
} uhn FELUCCA_USB_HOST_RAM;
static void uh_track(uint32_t p)                        /* TIMER5: an event the session's input queued */
{
    const uint32_t st = p >> 8 & 0xFFu, c = st & 15u, d1 = p >> 16 & 127u, d2 = p >> 24 & 127u;
    uint32_t *const w = &uhn.held[c][d1 >> 5];
    const uint32_t b = 1u << (d1 & 31u);
    if ((st & 0xF0u) == 0x90u && d2)
        *w |= b;
    else if ((st & 0xF0u) == 0x80u || (st & 0xF0u) == 0x90u)
        *w &= ~b;
    else if ((st & 0xF0u) == 0xB0u && d1 == 64u)
        uhn.ped = (uint16_t)(d2 >= 64u ? uhn.ped | 1u << c : uhn.ped & ~(1u << c));
}
static UH_COLD void uh_release(void)                            /* main loop: what an ended session held, let go */
{
    uint32_t f;
    if (uhn.ri >= UH_REL_N)
        return;
    f = UH_LOCK();
    while (uhn.ri < UH_REL_N && mi_w - mi_r < MQ / 2u && !midi_in_overflow) {   /* (half the ring left to the others) */
        uint32_t *const w = uhn.ri < 64u ? &uhn.held[uhn.ri >> 2][uhn.ri & 3u] : 0;
        const uint32_t x = w ? *w : uhn.ped;
        if (!x) {
            uhn.ri++;
            continue;
        }
        {
            const uint32_t k = (uint32_t)__builtin_ctz(x);
            if (w) {
                *w = x & (x - 1u);
                midi_enqueue(0x08u | (0x80u | uhn.ri >> 2) << 8 | ((uhn.ri & 3u) << 5 | k) << 16, 1u);   /* (a note-off,
                                                         * velocity 0) */
            } else {
                uhn.ped = (uint16_t)(x & (x - 1u));
                midi_enqueue(0x0Bu | (0xB0u | k) << 8 | 64u << 16, 1u);   /* (the pedal up) */
            }
        }
    }
    UH_UNLOCK(f);
}
#endif


/* ------------------------------------------------ main loop: control --- */
static UH_COLD UH_NOINLINE void uh_wait(uint32_t ms)                        /* main loop only */
{
    uint32_t t = fm1_ms;
    while (fm1_ms - t < ms)
        fm1_wdt_feed();
}

/* CSR0 (host) until want_set bits are all set and want_clr are all clear: >= 0 the CSR0, < 0 a stall / error / timeout */
static UH_COLD UH_NOINLINE int uh_csr0(uint32_t want_set, uint32_t want_clr)
{
    uint32_t t = fm1_ms, v;
    for (;;) {
        v = sie_rd(S_CSR0);
        if (v & 0x04u) {                                /* RxStall */
            sie_wr(S_CSR0, 0);
            return -2;
        }
        if (v & 0x10u) {                                /* Error: no answer */
            sie_wr(S_CSR0, 0);
            return -1;
        }
        if ((v & want_set) == want_set && !(v & want_clr))
            return (int)v;
        if (fm1_ms - t > 500u)
            return -3;
        fm1_wdt_feed();
    }
}

/* One control transfer to `addr`: SETUP, the IN data stage if any, the status stage. Bytes read, or < 0.
 * Only requests without an OUT data stage (every one used here). */
static UH_COLD UH_NOINLINE int uh_ctl(uint8_t addr, uint8_t rt, uint8_t rq, uint16_t val, uint16_t idx, uint16_t len, uint8_t *out,
                  uint8_t mps)
{
    uint32_t got = 0, n, i;
    int r;
    sie_wr(S_FADDR, addr);
    sie_wr(S_INDEX, 0);
    ep0buf[0] = rt;
    ep0buf[1] = rq;
    ep0buf[2] = (uint8_t)val;
    ep0buf[3] = (uint8_t)(val >> 8);
    ep0buf[4] = (uint8_t)idx;
    ep0buf[5] = (uint8_t)(idx >> 8);
    ep0buf[6] = (uint8_t)len;
    ep0buf[7] = (uint8_t)(len >> 8);
    fm1_usb_ep0_send(ep0buf, 8);
    sie_wr(S_CSR0, 0x0Au);                              /* SetupPkt | TxPktRdy */
    r = uh_csr0(0, 0x02u);
    if (r < 0)
        return r;
    if (len && (rt & 0x80u)) {
        while (got < len) {
            sie_wr(S_CSR0, 0x20u);                      /* ReqPkt */
            r = uh_csr0(0x01u, 0);
            if (r < 0)
                return r;
            n = sie_rd(S_COUNT0);
            if (n > 64u)
                n = 64u;
            fm1_usb_rx_sync();
            for (i = 0; i < n && got + i < len; i++)
                out[got + i] = ep0buf[i];
            sie_wr(S_CSR0, 0);                          /* RxPktRdy done */
            got += n;
            if (n < mps)
                break;
        }
        if (got > len)
            got = len;
        sie_wr(S_CSR0, 0x42u);                          /* status: StatusPkt | TxPktRdy (zero-length OUT) */
        r = uh_csr0(0, 0x02u);
    } else {
        sie_wr(S_CSR0, 0x60u);                          /* status: StatusPkt | ReqPkt (zero-length IN) */
        r = uh_csr0(0x01u, 0);
        if (r >= 0)
            sie_wr(S_CSR0, 0);
    }
    return r < 0 ? r : (int)got;
}

/* ---------------------------------------------------- enumeration --- */
static int uh_hub_probe(uint8_t addr, uint8_t mps, uint8_t cfgval, uh_midi_t *m);

/* The device at address 0 (just reset): give it an address, read its configuration, and if it has a USB-MIDI
 * streaming interface select it. 1 = found, 0 = no (including a hub below depth 0 and a device that fails). */
static UH_COLD UH_NOINLINE int uh_probe(uint8_t depth, uh_midi_t *m)
{
    uint8_t d8[8], mps, cls, addr = uh.next_addr++;
    uint32_t total;
    int r;
    uhd_step(UHS_DESC8);
    r = uh_ctl(0, 0x80, 6, 0x0100, 0, 8, d8, 8);        /* GET_DESCRIPTOR(device), first 8 bytes */
    if (r < 8)
        return 0;
    mps = d8[7] == 16u || d8[7] == 32u || d8[7] == 64u ? d8[7] : 8u;
    cls = d8[4];
    uhd_step(UHS_ADDR);
    if (uh_ctl(0, 0x00, 5, addr, 0, 0, 0, mps) < 0)     /* SET_ADDRESS */
        return 0;
    uh_wait(10);                                        /* the device settles to its new address */
    uhd_step(UHS_CFG9);
    r = uh_ctl(addr, 0x80, 6, 0x0200, 0, 9, uh_cfg, mps);
    if (r < 9)
        return 0;
    total = (uint32_t)(uh_cfg[2] | uh_cfg[3] << 8);
    if (total > sizeof uh_cfg)
        total = sizeof uh_cfg;
    if (total > 9u) {
        uhd_step(UHS_CFG);
        r = uh_ctl(addr, 0x80, 6, 0x0200, 0, (uint16_t)total, uh_cfg, mps);
        if (r < 9)
            return 0;
        total = (uint32_t)r;
    }
#if FELUCCA_USB_HOST_HUB
    if (cls == 9u) return depth == 0u ? uh_hub_probe(addr, mps, uh_cfg[5], m) : 0;
#else
    if (cls == 9u) return 0;
#endif
    if (!uh_parse_midi(uh_cfg, total, m))
        return 0;
    uhd_step(UHS_SETCFG);
    if (uh_ctl(addr, 0x00, 9, m->cfg, 0, 0, 0, mps) < 0)   /* SET_CONFIGURATION */
        return 0;
    if (m->alt) uhd_step(UHS_SETIF);
    if (m->alt && uh_ctl(addr, 0x01, 11, m->alt, m->iface, 0, 0, mps) < 0)   /* SET_INTERFACE */
        return 0;
    uh.dev = addr;
    return 1;
}

/* Probe only this downstream port; keep the hub and the other devices configured. Each port reuses its
 * address on reconnect, so repeated hot-plugs cannot exhaust the USB address space. */
static int uh_port_probe(uint8_t addr, uint8_t mps, uint8_t p, uint32_t st, uint8_t depth, uint8_t abase, uh_midi_t *m);
static UH_COLD int uh_hub_port_probe(uint8_t p, uint32_t st, uh_midi_t *m)
{
    return uh_port_probe(uh.hub_addr, uh.hub_mps, p, st, 1u, UH_FIRST_ADDR, m);
}
/* (1.19.57) a hub's port p at any depth: reset, then the device at abase + p (the root hub's ports 2..8, a hub
 * behind it 10..16) probed at depth */
static UH_COLD int uh_port_probe(uint8_t addr, uint8_t mps, uint8_t p, uint32_t st, uint8_t depth, uint8_t abase, uh_midi_t *m)
{
    uint8_t b[4];
    uint32_t t;
    if (!(st & 0x0001u) || (st & 0x0200u))              /* nothing there, or low speed */
        return 0;
    uhd_step(UHS_HUBPORT);
    if (uh_ctl(addr, 0x23, 3, 4, p, 0, 0, mps) < 0)    /* SET_FEATURE(PORT_RESET) */
        return 0;
    t = fm1_ms;
    for (;;) {
        if (uh_ctl(addr, 0xA3, 0, 0, p, 4, b, mps) >= 4 && (b[2] & 0x10u))   /* C_PORT_RESET */
            break;
        if (fm1_ms - t > 500u)
            return 0;
        uh_wait(10);
    }
    uh_ctl(addr, 0x23, 1, 20, p, 0, 0, mps);            /* CLEAR_FEATURE(C_PORT_RESET) */
    if (uh_ctl(addr, 0xA3, 0, 0, p, 4, b, mps) < 4 || !(b[0] & 0x02u))   /* enabled? */
        return 0;
    uh_wait(20);                                        /* reset recovery */
    uh.next_addr = (uint8_t)(abase + p);
    return uh_probe(depth, m);
}

#if FELUCCA_USB_HOST_HUB
/* Read and acknowledge connection changes, including disconnects and unsupported devices. An unresponsive
 * hub is left alone until root unplug/replug, rather than repeating a blocking control timeout forever. */
static UH_COLD int uh_hub_status(uint8_t p, uint8_t *b)
{
    if (uh_ctl(uh.hub_addr, 0xA3, 0, 0, p, 4, b, uh.hub_mps) < 4 ||
        ((b[2] & 1u) && uh_ctl(uh.hub_addr, 0x23, 1, 16, p, 0, 0, uh.hub_mps) < 0)) {
        uh.hub_addr = 0;
        return 0;
    }
    return 1;
}

/* Configure and power the root hub once. After the initial scan, idle polling uses connection-change bits. */
static UH_COLD int uh_hub_probe(uint8_t addr, uint8_t mps, uint8_t cfgval, uh_midi_t *m)
{
    uint8_t b[16], ports, p;                            /* (the hub descriptor is 9 bytes with <= 7 ports) */
    uint32_t good;
    uhd_step(UHS_HUB);
    if (uh_ctl(addr, 0x00, 9, cfgval, 0, 0, 0, mps) < 0)
        return 0;
    if (uh_ctl(addr, 0xA0, 6, 0x2900, 0, 9, b, mps) < 7)   /* hub descriptor */
        return 0;
    ports = b[2] > 7u ? 7u : b[2];
    uhd_step(UHS_HUBPWR);
    good = (uint32_t)b[5] * 2u;                         /* bPwrOn2PwrGood, in 2 ms */
    for (p = 1; p <= ports; p++)
        uh_ctl(addr, 0x23, 3, 8, p, 0, 0, mps);         /* SET_FEATURE(PORT_POWER) */
    uh_wait((good < 100u ? 100u : good) + 100u);        /* power good, then the devices announce themselves */
    uh.hub_addr = addr;
    uh.hub_mps = mps;
    uh.hub_ports = ports;
    uh.hub_poll_port = 1;
    uh.hub_poll_ms = fm1_ms;
    for (p = 1; p <= ports; p++) {
        if (!uh_hub_status(p, b))
            return 0;
        if (uh_hub_port_probe(p, (uint32_t)(b[0] | b[1] << 8), m))
            return 1;
    }
    return 0;
}


#endif /* FELUCCA_USB_HOST_HUB */

/* Host EP1 has independent RX/TX DMA slots. Both target endpoints belong to this device and alternate setting. */
static UH_COLD UH_NOINLINE void uh_start_ep(const uh_midi_t *m)
{
    sie_wr(S_FADDR, uh.dev);
    sie_wr(S_INDEX, 1);
    uh.in_ep = m->in_ep;
    uh.out_mps = (uint8_t)m->out_mps;
    uh.tx_count = uh.tx_errors = 0;
    uh.line_idle = 0;
    if (m->in_ep) {
        fm1_usb_ep_rxbuf(1, uh_rx);
        sie_wr(S_RXMAXP, 0xFF);
        sie_wr(S_RXCSR1, 0x90);                         /* clear data toggle, flush */
        sie_wr(S_RXCSR2, 0);
        sie_wr(S_RXTYPE, (uint32_t)(m->in_type << 4 | m->in_ep));
        sie_wr(S_RXINTERVAL, m->in_type == 3u ? m->in_interval : 0u);
        sie_wr(S_RXCSR1, 0x20u);                        /* ReqPkt */
    }
    if (m->out_ep) {
        fm1_usb_ep_txbuf(1, ep1tx);
        sie_wr(S_TXMAXP, 0xFF);                         /* AC79 USB0's DMA maximum, as in the device driver */
        sie_wr(S_TXCSR1, 0x48);                         /* ClrDataTog | FlushFIFO, only at endpoint start */
        sie_wr(S_TXCSR2, 0x20);                         /* MODE: TX half of a bidirectional endpoint */
        sie_wr(S_TXTYPE, (uint32_t)(m->out_type << 4 | m->out_ep));
        sie_wr(S_TXINTERVAL, m->out_type == 3u ? m->out_interval : 0u);
    }
    fm1_usb_ep_enable(1u << 1);
    uh.errors = 0;
    uh.fault = 0;
    RING_PUBLISH();
    uhd_step(UHS_RUN);
    uh.run = 1;
}

/* Stop admitting output before discarding queued notes. The app consumes midi_usb_lost to release USB
 * input owners and arrange output cleanup, including a packet with an uncertain ACK. */
static UH_COLD UH_NOINLINE void uh_session_end(void)
{
    uh.run = 0;
    uh.out_mps = 0;
    uh.tx_count = 0;
    mo_r = mo_w;
    RING_PUBLISH();
#if FELUCCA_USB_HOST_RELEASE
    uhn.ri = 0;                                         /* (its notes let go at once, the rest in the next passes) */
    uh_release();
#endif
}

/* the controller's port as a host with nothing attached yet */
static UH_COLD UH_NOINLINE void uh_host_up(void)
{
    usb.timeouts = 0;
    fm1_usb_reset();
    uh_wait(25);
    fm1_usb_host_attach(ep0buf);
    uh_wait(25);
    sie_wr(S_INTRUSBE, 0);
    sie_wr(S_INTRTX1E, 0);
    sie_wr(S_INTRTX2E, 0);
    sie_wr(S_INTRRX1E, 0);
    sie_wr(S_INTRRX2E, 0);
    fm1_usb_ep_enable(0x1Fu);
    sie_wr(S_FADDR, 0);
    sie_wr(S_DEVCTL, 0x03u);                            /* session + host request */
    uh.seen = 0;
    uh.line_idle = 0;
    uh.hub_addr = 0;
    uhd_step(UHS_WAIT);
}

/* a device is on the line: reset the bus and find the MIDI endpoint */
static UH_COLD UH_NOINLINE void uh_connect(void)
{
    uh_midi_t m;
    uint32_t k, ok = 0;
    if (sie_rd(S_DEVCTL) & 0x20u) {                     /* low speed (FSDev is bit 6, LSDev bit 5) */
        uhd_step(UHS_LOW);
        if (!uh.tried)
            uh.msg = UH_MSG_LOW;                        /* said once per attach, as NO MIDI is */
        uh.tried = 1;
        return;
    }
    {   /* (1.19.57) the bus reset as USB 2.0 times a root port's (TDRSTR 50 ms; was 30 ms), 100 ms of recovery (was
         * 30), and again with 200, 400, 800 ms when the first request got no answer at all (some hubs answer late; a
         * powered USB-C hub on the FM-1 needed six unanswered requests before its first answer) */
        for (k = 0; k < 4u && !ok; k++) {
            uhd_step(UHS_RESET);
            sie_wr(S_POWER, 0x08u);                     /* bus reset */
            uh_wait(50);
            sie_wr(S_POWER, 0);
            uh_wait(100u << k);
            uh.next_addr = UH_FIRST_ADDR;
            ok = (uint32_t)uh_probe(0, &m);
            if (ok) break;
        }
    }
    if (ok) {
        uh_start_ep(&m);
        uh.msg = UH_MSG_MIDI;
        uh.tried = 0;
    } else {
        if (!uh.tried)
            uh.msg = UH_MSG_NOMIDI;                     /* said once per attach */
        uh.tried = 1;
        uhd_step(UHS_TRIED);
    }
}

/* GLO > MIDI IN = HOST (ui_midip.c): request host mode (1) or the device again (0); usb_host_task does the switch */
static void usb_host_switch(uint32_t on) { uh.want = (uint8_t)(on != 0u); }

/* Main loop. usb_host_switch requests the mode; this finds and keeps a controller. */
static UH_COLD UH_NOINLINE void usb_host_task(uint32_t now)
{
#if FELUCCA_USB_HOST_RELEASE
    uh_release();
#endif
    if (usb.detached)
        return;
    if (uh.want != uh.on) {
        usb.up = 0;                                     /* TIMER5 leaves the SIE to this context */
        RING_PUBLISH();
        usb.config = 0;
        usb.suspended = 0;
        uh_session_end();
        uh.fault = 0;
        uh.tried = 0;
        if (uh.want) {
#if FELUCCA_UAC
            uac_stream(0);
#endif
#if FELUCCA_UAC_OUT
            uo_stream(0);
#endif
#if FELUCCA_CDC
            cdc.dtr = cdc.e0_rx = cdc.rx_pend = 0;
#endif
#if FELUCCA_OTA
            so_r = so_w;
            sx_collect = sx_ready = sx_busy = 0;
#endif
#if FELUCCA_MIRROR
            mr_r = mr_w;
            tx_mid = 0;
#endif
            usb.sx_on = 0;
            fm1_usb_off();
            uh.on = 1;
            RING_PUBLISH();
            uh_host_up();
            uh.retry_ms = now;
            uh.msg = UH_MSG_ON;
        } else {
            uh.on = 0;
            RING_PUBLISH();
            uhd_step(UHS_OFF);
            fm1_usb_off();
            usb_retry_force = 1u;                       /* usb_retry makes the port a device again at once */
            uh.msg = UH_MSG_OFF;
        }
        return;
    }
    if (!uh.on)
        return;
    if (uh.fault) {                                     /* stall, or the controller stopped answering (TIMER5 cleared run) */
        uh_session_end();
        uh.fault = 0;
        uh_host_up();
        uh.retry_ms = now + 500u;
        uh.msg = UH_MSG_LOST;
        return;
    }
    if (uh.run)
        return;
    if ((int32_t)(now - uh.t_ms) < 20 || (int32_t)(now - uh.retry_ms) < 0)
        return;
    uh.t_ms = now;
    if (!fm1_usb_line()) {
        uh.seen = 0;
        if (uh.line_idle < 5u) uh.line_idle++;
        if (uh.line_idle >= 5u) {                       /* debounce root disconnect while idle too */
            uh.tried = 0;
            uh.hub_addr = 0;
        }
        if (uh.line_idle >= 5u) uhd_step(UHS_WAIT);   /* (unplugged: waiting again) */
        return;
    }
    uh.line_idle = 0;
    if (uh.tried) return; /* wait for root unplug/replug (no hotplug poll, saves XIP) */
    if (uh.seen < 5u) {                                 /* 100 ms of a steady line before the bus reset */
        uh.seen++;
        uhd_step(UHS_SEEN);
        return;
    }
    uh.seen = 0;
    uh_connect();
}

/* ------------------------------------------------------ TIMER5 ISR --- */
static UH_NOINLINE void uh_fail(void)
{
    uh.run = 0;
    uh.fault = 1;
}

/* Retain ring slots and the DMA buffer until ACK. A NAK or transient error retries the same data toggle;
 * a stall, repeated errors or 500 ms without completion hands recovery to the main loop. Never wait here. */
static UH_NOINLINE void uh_tx_poll(void)
{
    uint32_t csr = sie_rd(S_TXCSR1), n = 0;
    if (uh.tx_count) {
        if ((csr & 0x20u) || fm1_ms - uh.tx_ms >= 500u) {
            uh_fail();
            return;
        }
        if (csr & 0x84u) {                              /* Error / NAK timeout */
            if ((csr & 4u) && ++uh.tx_errors >= UH_MAX_ERRORS) {
                uh_fail();
                return;
            }
            sie_wr(S_TXCSR1, 0x01u);                    /* retry retained FIFO, preserving data toggle */
            return;
        }
        if (csr & 0x03u) return;                        /* TxPktRdy / FIFONotEmpty: no ACK yet */
        RING_PUBLISH();
        mo_r += uh.tx_count;
        uh.tx_count = uh.tx_errors = 0;
    }
    while (mo_r + n / 4u != mo_w && n + 4u <= uh.out_mps) {
        uint32_t p = midi_out_q[(mo_r + n / 4u) % MQ];
        ep1tx[n] = (uint8_t)p;
        ep1tx[n + 1] = (uint8_t)(p >> 8);
        ep1tx[n + 2] = (uint8_t)(p >> 16);
        ep1tx[n + 3] = (uint8_t)(p >> 24);
        n += 4u;
    }
    if (!n) return;
    uh.tx_count = (uint8_t)(n / 4u);
    uh.tx_ms = fm1_ms;
    fm1_usb_ep_send(1, ep1tx, n);
    sie_wr(S_TXCSR1, 0x01u);
}

static UH_NOINLINE void uh_poll(void)
{
    uint32_t csr, n, i;
    if (!fm1_usb_line()) {
        /* EOP also drives SE0 briefly. Require 8 ms of idle samples, not one sample during a packet. */
        if (++uh.line_idle >= 16u) uh_fail();
        return;
    }
    uh.line_idle = 0;
    sie_wr(S_INDEX, 1);
    if (uh.out_mps) uh_tx_poll();
    if (!uh.run || !uh.in_ep) return;
    csr = sie_rd(S_RXCSR1);
    if (csr & 0x40u) {                                  /* RxStall: the endpoint is gone */
        uh_fail();
        return;
    }
    if (csr & 0x0Cu) {                                  /* Error / DataError: no usable answer */
        if (++uh.errors >= UH_MAX_ERRORS) {
            uh_fail();
            return;
        }
        sie_wr(S_RXCSR1, 0x20u);                        /* the flags clear (written 0) and the request goes again; the
                                                         * data toggle stays: it is reset when the endpoint starts only */
        return;
    }
    if (csr & 0x01u) {                                  /* a packet is in uh_rx */
        n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
        if (n > 64u)
            n = 64u;
        fm1_usb_rx_sync();
#ifndef FELUCCA_LOADER
        if (MQ - (mi_w - mi_r) < EP1_ROOM)
            return;                                     /* ring too full: the packet stays, retried next poll */
#endif
        for (i = 0; i + 3u < n; i += 4u) {
            uint32_t p = uh_midi_ok((uint32_t)uh_rx[i] | (uint32_t)uh_rx[i + 1] << 8 |
                                    (uint32_t)uh_rx[i + 2] << 16 | (uint32_t)uh_rx[i + 3] << 24);
            if (p)
                p = uh_shape(p);                        /* (ARBI MPE 1: the FM-1's octave; MPE: off the master) */
            if (p) {
                midi_enqueue(p, 1u);
#if FELUCCA_USB_HOST_RELEASE
                uh_track(p);
#endif
                uh.events++;
            }
        }
        uh.pkts++;
        uh.errors = 0;
        sie_wr(S_RXCSR1, 0x10u);                        /* release the packet */
        sie_wr(S_RXCSR1, 0x20u);                        /* and ask for the next */
        return;
    }
    if (!(csr & 0x20u))                                 /* nothing pending: ask */
        sie_wr(S_RXCSR1, 0x20u);
}
#endif /* FELUCCA_USB_HOST */
