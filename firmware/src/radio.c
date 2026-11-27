/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal (from fm1-ble, fm1-ctl and fm1-base's device/radio.c)
 * Changed for ARBI MPE 1 (the MPE fork of Felucca): Felucca's main loop, audio and MIDI queue; the Seaboard's link
 * (a remembered device found again and connected by itself); no flash object of its own (below). */
/* Bluetooth MIDI (FELUCCA_BT, the ARBI MPE 1 BT build: tools/build.py FELUCCA_BT=1). JieLi's BT controller and
 * stack (btctrler.a, btstack.a, wl_rf_common.a: Apache-2.0, binary only, from the AC79 SDK) on erik37 / fm1-base's
 * shim (firmware/ble/shim: what those libraries expect of an RTOS, run from the main loop) and its BLE MIDI service
 * (firmware/ble/midi/le_midi.c, BLE_MIDI_CENTRAL): the FM-1 connects to a MIDI device (the ROLI Seaboard) as a
 * central, and a computer can connect to it ("FM-1") at the same time.
 *
 *   GLO > BT (ui_draw.c / ui_input.c GR_BT): KNOB 1 BT ON / OFF, KNOB 2 the device found, KNOB 4 LINK (OCT+:
 *   connect the device picked, or let the connected one go). A device connected is remembered (settings
 *   mpe_more[6..7], a hash of its address): while it is not connected the FM-1 looks for it and connects again by
 *   itself (power on, the Seaboard switched on later, a link lost).
 *   MIDI in: the stack's messages (main loop) wait in bt_in_q; TIMER5 (usb_poll's context) moves them into the
 *   MIDI queue (usb.c midi_enqueue, source 1: as USB's, the Seaboard plays as it does over the cable).
 *   MIDI out: none (the FM-1 sends nothing over Bluetooth).
 *   The radio's address: made at every start (no flash object of its own: the store has no free pair; a MIDI
 *   device does not pair, and the computer's list shows FM-1 again).
 * Included by felucca.c after usb.c (midi_enqueue) and before audio.c (radio_quiet). */
#include "shim.h"

static void settings_later(void);                 /* (ui.c) */
static void ui_message(const char *s);

static uint8_t bt_off;                            /* GLO > BT: OFF (settings mpe_more[5] bit 0) */
static uint16_t bt_mem;                           /* the remembered device: its address's hash, 0 = none (mpe_more[6..7]) */

/* ---- the platform the shim asks for */
uint32_t shim_irq_save(void);
void shim_irq_restore(uint32_t f);
uint32_t shim_ms(void)
{
    static uint32_t last, acc, ms;
    uint32_t f = shim_irq_save(), now = fm1_ticks(), r;
    acc += now - last;
    last = now;
    if (acc >= 1000u * FM1_TICKS_PER_US) {
        ms += acc / (1000u * FM1_TICKS_PER_US);
        acc %= 1000u * FM1_TICKS_PER_US;
    }
    r = ms;
    shim_irq_restore(f);
    return r;
}

static volatile uint32_t shim_depth;
uint32_t shim_irq_save(void)                     /* nests, unlike irq_save(): the shim calls itself */
{
    fm1_irq_off();
    return shim_depth++;
}
void shim_irq_restore(uint32_t f)
{
    (void)f;
    if (shim_depth && --shim_depth == 0)
        fm1_irq_on();
}
int shim_in_irq(void) { return 0; }
volatile uint32_t shim_isr_blocks;                /* waits refused in an interrupt (os.c; with SHIM_WIFI only) */
uint32_t shim_irq_hold(void) { fm1_irq_off(); return shim_depth; }   /* (SHIM_WIFI only: not called) */
void shim_irq_resume(uint32_t depth)
{
    shim_depth = depth;
    if (!depth)
        fm1_irq_on();
}
void shim_idle(void)                              /* every task waits: what is due runs, the watchdog is fed */
{
    static uint8_t in;
    fm1_wdt_feed();
    if (!in) {
        in = 1;
        shim_timers();
        in = 0;
    }
}
void shim_reboot(void) { fm1_reboot(); }
void shim_wdt(void) { fm1_wdt_feed(); }
/* the shim's delays (JieLi's delay_us): from RAM, timed by TIMER4, nothing called (the radio trim, ~500 ms of high
 * current with the flash unreadable, runs from RAM) */
__attribute__((section(".ram_text"), noinline, used)) void shim_delay_us(uint32_t us) { fm1_busy_us_inl(us); }
/* the radio's interrupts sit above TIMER5 (4) and the audio (3): JieLi asks for 0..2, mapped to 5..7 */
void shim_request_irq(int index, int prio, void (*handler)(void))
{
    uint32_t f = shim_irq_save();
    fm1_guard_unlock_top();
    fm1_irq_attach((uint32_t)index, handler, (uint32_t)(prio + 5 > 7 ? 7 : prio + 5));
    fm1_guard_lock_top();
    shim_irq_restore(f);
}

/* a short log (MENU's console shows nothing of it; kept for a debugger: the last lines in RAM) */
#define BT_LOG_N 16u
static char bt_log[BT_LOG_N][32];
static uint32_t bt_log_w;
void shim_log(const char *s)
{
    char *d = bt_log[bt_log_w++ % BT_LOG_N];
    uint32_t i;
    for (i = 0; i < 31u && s[i]; i++)
        d[i] = s[i] >= 32 && s[i] < 127 ? s[i] : ' ';
    d[i] = 0;
}
int shim_store_load(void *dst, uint32_t max) { (void)dst; (void)max; return -1; }   /* (no flash object: above) */
int shim_store_save(const void *src, uint32_t len) { (void)src; (void)len; return 0; }

/* the BT address: one made at this start (a static random address) */
const uint8_t *bt_get_mac_addr(void)
{
    static uint8_t mac[6], made;
    uint32_t i, h = 2166136261u;
    if (made)
        return mac;
    for (i = 0; i < 6u; i++) {
        h = (h ^ fm1_ticks() ^ (h >> 13)) * 16777619u;
        mac[i] = (uint8_t)(h >> 8);
    }
    mac[0] = (uint8_t)((mac[0] & 0xFC) | 0xC0);
    made = 1;
    return mac;
}

/* ---- the start: the render held while the radio calibrates. The trim draws ~500 ms of high current and what is
 * read from the flash meanwhile can come back corrupted (fm1-ble's notes): the audio renders silence for the first
 * second (audio.c: the engines run from the flash), until the stack is ready or 15 s have gone */
static volatile uint8_t radio_quiet;
/* a Bluetooth start that never got ready (it crashed, or the watchdog fired) leaves this set through the reset
 * (.noinit): the next power-on does not start Bluetooth, says so, and comes up as the USB build does */
#define BT_START_MAGIC 0x42545331u                /* "BTS1" */
static uint32_t bt_start_mark __attribute__((section(".noinit")));
static uint8_t bt_failed;
static uint32_t radio_t0;
enum { BT_OFF, BT_STARTING, BT_READY };
static volatile uint8_t ble_state;
static void radio_settle(int ready)
{
    if (radio_quiet && shim_ms() - radio_t0 > 1000u && (ready || shim_ms() - radio_t0 > 15000u))
        radio_quiet = 0;
}

/* ---- MIDI in: the stack's (main loop) -> TIMER5 -> the MIDI queue */
#define BT_Q 128u
static uint32_t bt_in_q[BT_Q];
static volatile uint32_t bt_in_w, bt_in_r;
static uint32_t bt_rx_count, bt_rx_drops;
void ble_midi_receive(uint32_t pkt)               /* le_midi.c, in the main loop: a USB-MIDI packet (cin | status << 8..) */
{
    if (bt_in_w - bt_in_r < BT_Q) {
        bt_in_q[bt_in_w % BT_Q] = pkt & ~0xF0u;   /* (cable 0) */
        RING_PUBLISH();
        bt_in_w++;
        bt_rx_count++;
    } else {
        bt_rx_drops++;
    }
}
static void bt_midi_feed(void)                    /* TIMER5 ISR (main.c), usb_poll's context: the one producer of the queue */
{
    while (bt_in_r != bt_in_w) {
        if (!midi_enqueue(bt_in_q[bt_in_r % BT_Q], 1u))
            break;                                /* (full: the rest next tick) */
        bt_in_r++;
    }
}

/* ---- the stack */
extern void btstack_init(void);
extern void bt_ble_init(void);
extern void lmp_set_sniff_disable(void);
extern void bt_max_pwr_set(uint8_t pwr, uint8_t pg_pwr, uint8_t iq_pwr, uint8_t ble_pwr);
extern void lib_make_ble_address(uint8_t *ble, uint8_t *edr);
extern int le_controller_set_mac(void *addr);
extern int ble_midi_connected(void);
extern void ble_midi_enable(int on);
extern void ble_midi_scan(int on);
extern int ble_midi_found(int i, char *name, int *rssi);
extern int ble_midi_found_addr(int i, uint8_t *addr);
extern int ble_midi_connect(int i);
extern void ble_midi_disconnect(void);
extern int ble_midi_central_state(void);
extern void ble_midi_poll(void);
enum { BT_MC_OFF, BT_MC_SCANNING, BT_MC_CONNECTING, BT_MC_SEARCHING, BT_MC_READY };   /* le_midi.c BLE_MC_* */

struct bt_event_s { uint8_t event; uint8_t args[7]; uint32_t value; };
void shim_bt_event(int from, const void *event, int len)
{
    const struct bt_event_s *e = event;
    (void)len;
    if (from == 3 && e && e->event == 3 && ble_state == BT_STARTING) {   /* BT_EVENT_FROM_CON, BT_STATUS_INIT_OK */
        shim_log("BT ready");
        bt_start_mark = 0;
        bt_ble_init();
        ble_state = BT_READY;
        if (bt_off)
            ble_midi_enable(0);
    }
}

static void ble_start(void)
{
    static uint8_t os_up;
    uint8_t addr[6];
    if (ble_state != BT_OFF)
        return;
    bt_start_mark = BT_START_MAGIC;
    ble_state = BT_STARTING;
    radio_t0 = shim_ms();
    radio_quiet = 1;
    if (!os_up) {
        os_up = 1;
        shim_os_init();
        fm1_guard_stack_floor(shim_stacks_lo());  /* the tasks' stacks are in the pool */
    }
    lmp_set_sniff_disable();
    bt_max_pwr_set(8, 6, 6, 11);                  /* classic 8 (unused), BLE at the top (fm1-base's measurements) */
    lib_make_ble_address(addr, (uint8_t *)bt_get_mac_addr());
    le_controller_set_mac(addr);
    btstack_init();
}

/* ---- the device: found, picked, connected; the remembered one connected again by itself */
#define BT_DEV_MAX 8
static uint8_t bt_pick;                           /* GLO > BT KNOB 2: the device found the LINK connects */
static uint8_t bt_page_up;                        /* GLO > BT is on the screen (it scans meanwhile) */
static uint8_t bt_asked;                          /* LINK asked a connection (it is remembered once ready) */
static uint8_t bt_was_ready;
static uint32_t bt_retry_t;                       /* when to look for the remembered device again */
static char bt_name[21];                          /* the device connecting or connected */
static uint16_t bt_hash(const uint8_t *a)
{
    uint32_t h = 2166136261u, i;
    for (i = 0; i < 6u; i++)
        h = (h ^ a[i]) * 16777619u;
    h ^= h >> 16;
    return (uint16_t)(h ? h : 1u);
}
static int bt_count(void)
{
    int n = 0;
    while (n < BT_DEV_MAX && ble_state == BT_READY && ble_midi_found(n, 0, 0))
        n++;
    return n;
}
static void bt_link(int i)                        /* connect device i of the scan */
{
    if (ble_midi_found(i, bt_name, 0) && ble_midi_connect(i) == 0)
        bt_asked = 1;
}

static void ble_poll(void)                        /* the main loop: timers, then every BT task that can run */
{
    int st;
    if (ble_state == BT_OFF)
        return;
    shim_timers();
    shim_run();
    ble_midi_poll();
    radio_settle(ble_state == BT_READY);
    if (ble_state != BT_READY)
        return;
    st = ble_midi_central_state();
    if (st == BT_MC_READY) {
        if (!bt_was_ready) {
            uint8_t a[6];
            bt_was_ready = 1;
            if (bt_asked && ble_midi_found_addr(-1, a)) {   /* (-1: the device connected) */
                bt_mem = bt_hash(a);
                settings_later();
            }
            bt_asked = 0;
            ui_message("BT CONNECTED");
        }
        return;
    }
    if (bt_was_ready) {                           /* the link went: look for it again in a moment */
        bt_was_ready = 0;
        bt_retry_t = shim_ms() + 2000u;
        ui_message("BT DEVICE LOST");
    }
    if (bt_off || st == BT_MC_CONNECTING || st == BT_MC_SEARCHING)
        return;
    if (st == BT_MC_OFF && (bt_page_up || (bt_mem && (int32_t)(shim_ms() - bt_retry_t) >= 0)))
        ble_midi_scan(1);                         /* (the list starts empty) */
    else if (st == BT_MC_SCANNING && !bt_page_up && !bt_mem)
        ble_midi_scan(0);
    if (st == BT_MC_SCANNING && bt_mem) {         /* the remembered device: connect as soon as it is seen */
        int i, n = bt_count();
        uint8_t a[6];
        for (i = 0; i < n; i++)
            if (ble_midi_found_addr(i, a) && bt_hash(a) == bt_mem) {
                bt_link(i);
                bt_asked = 0;                     /* (already remembered) */
                bt_retry_t = shim_ms() + 3000u;   /* (no answer: the scan again after this) */
                break;
            }
    }
}

/* ---- for the page (ui_draw.c, ui_input.c, ui_graph.c) */
static int bt_ready(void) { return ble_state == BT_READY && ble_midi_central_state() == BT_MC_READY; }
static const char *bt_status(void)
{
    int st;
    if (bt_off)
        return "OFF";
    if (bt_failed && ble_state == BT_OFF)
        return "FAILED";
    if (ble_state != BT_READY)
        return "STARTING";
    st = ble_midi_central_state();
    return st == BT_MC_READY ? "CONNECTED" : st == BT_MC_CONNECTING || st == BT_MC_SEARCHING ? "CONNECTING" :
           st == BT_MC_SCANNING ? "LOOKING" : "IDLE";
}
static void bt_set_on(int on)                     /* GLO > BT KNOB 1 */
{
    bt_off = (uint8_t)!on;
    if (ble_state == BT_READY) {
        if (!on) {
            ble_midi_scan(0);
            ble_midi_disconnect();
        }
        ble_midi_enable(on);
    } else if (on && ble_state == BT_OFF) {
        ble_start();
    }
    settings_later();
}
static void bt_link_key(void)                     /* GLO > BT LINK (OCT+): connect the pick, or let the device go */
{
    if (bt_off || ble_state != BT_READY) {
        ui_message(bt_off ? "BT IS OFF" : "BT STARTING");
        return;
    }
    if (ble_midi_central_state() == BT_MC_READY || ble_midi_central_state() == BT_MC_CONNECTING ||
        ble_midi_central_state() == BT_MC_SEARCHING) {
        bt_mem = 0;                               /* let go and forget: it is not looked for again */
        bt_was_ready = 0;
        ble_midi_disconnect();
        settings_later();
        ui_message("BT LET GO");
        return;
    }
    if (!bt_count()) {
        ui_message("NO DEVICE FOUND");
        return;
    }
    bt_link(bt_pick < bt_count() ? bt_pick : 0);
    ui_message("BT CONNECTING");
}

/* power-on: Bluetooth starts unless GLO > BT is OFF */
static void bt_boot(void)
{
    bt_failed = bt_start_mark == BT_START_MAGIC;
    bt_start_mark = 0;
    if (bt_failed) {
        ui_message("BT FAILED LAST TIME: OFF");   /* (GLO > BT ON tries again) */
        return;
    }
    if (!bt_off)
        ble_start();
}
