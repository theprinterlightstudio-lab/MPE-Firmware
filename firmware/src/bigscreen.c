/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork: Big Screen, the FM-1's screen shown big on a viewer (FM Buddy's Manager > Big Screen, or any viewer of the
 * Big Screen protocol, version 2: USB MIDI SysEx F0 7D 'B' 'S' ..., FM Buddy's src/app/bigscreen.h, MIT, David
 * Konsumer). No copy of the screen: what lcd_fill / lcd_blit draw (lcd.c) is coded as it goes to the panel, into
 * RECT messages queued here, and editor.c bs_service sends them as the USB SysEx queue has room. Nothing at all is
 * coded or sent unless a viewer said hello in the last BS_TIMEOUT ms; a new viewer, a hello asking for everything, or a
 * message that found no room in the queue redraws the whole screen (ui.force) so the viewer has all of it again.
 * Kept light, so the MIDI the viewer routes (a Seaboard through FM Buddy) is never crowded out: a rectangle drawn again
 * with the same pixels, nothing drawn over it since, is not sent again (bs_seen); the messages go out at BS_RATE bytes
 * a millisecond at most (editor.c bs_send_some); a queue that fills drops the rest and redraws everything once it has
 * gone, at most every BS_REDRAW_MS. Only that whole redraw waits for the cable (bs_drain), the sound never does.
 *
 *   hello (viewer):  F0 7D 'B' 'S' 00 version flags F7          (flags 1: all of the screen again)
 *   INFO:            F0 7D 'B' 'S' 01 2 w(2) h(2) 0 F7          (240 x 240, RGB565)
 *   RECT:            F0 7D 'B' 'S' 02 x(2) y(2) w(2) rows(2) codes.. F7   (14-bit numbers, low 7 bits first)
 *   SYNC:            F0 7D 'B' 'S' 03 F7                        (all that changed is out)
 * A RECT's pixels in rows, left to right, as codes: 00iiiiii a colour of the message's cache (bs_hash), 010nnnnn the
 * last colour 1..32 times more, 0110nnnn b 33..2080 times, 011100hh b b a colour (16 bits, then cached). Each message
 * starts with an empty cache and the colour 0. Included by felucca.c after lcd.c's hooks need it (before lcd.c) */
#ifndef FELUCCA_BIGSCREEN
#define FELUCCA_BIGSCREEN 1
#endif
#if FELUCCA_BIGSCREEN
#define BS_MSG 180u                   /* the longest message: 60 USB MIDI packets, under the SysEx queue's 64 (usb.c SXQ) */
#if FELUCCA_BT
#define BS_Q 2048u                    /* queued messages (the pool; the BT build: a quarter, the radio's room) */
#else
#define BS_Q 8192u                    /* queued messages (the pool) */
#endif
#define BS_RATE 16u                   /* bytes a millisecond at most (16 KB/s: a quarter of what USB MIDI carries) */
#define BS_REDRAW_MS 1000u            /* a lost message's whole redraw: at most this often */
#define BS_SEEN 48u                   /* the rectangles remembered (bs_seen) */
#define BS_TIMEOUT 3000u
#define BS_CACHE 64u
static struct {
    uint8_t on, info, lost, sent, all, full;     /* a viewer; INFO owed; a message dropped; RECTs since SYNC; redraw all;
                                                  * a whole redraw going out (it may wait for the cable) */
    uint32_t heard, redrawn;                     /* ms of its last hello, of the last whole redraw */
    uint32_t qr, qw;                             /* the queue: bytes read / written (free running) */
} bs;
static uint8_t bs_q[BS_Q] __attribute__((section(".pool")));
static uint8_t bs_m[BS_MSG + 8u];                /* the message being coded */
static uint16_t bs_cache[BS_CACHE];
static uint32_t bs_k, bs_prev, bs_run, bs_x, bs_y, bs_w, bs_rows;
static struct { uint8_t x, y, w, h; uint32_t hash; } bs_seen_t[BS_SEEN];   /* (h 0: a free entry) */
static uint32_t bs_seen_n;
/* the rectangle x, y, w x h with these pixels went out already and nothing was drawn over it since: 1 (not again).
 * Otherwise it is remembered, and every remembered one it covers part of is forgotten */
static int bs_seen(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px, uint32_t c)
{
    uint32_t i, n = w * h, hash = 2166136261u, slot = BS_SEEN;
    if (w > 255u || h > 255u || x > 255u || y > 255u)
        return 0;
    for (i = 0; i < n; i++)
        hash = (hash ^ (px ? px[i] : c)) * 16777619u;
    hash |= 1u;
    for (i = 0; i < BS_SEEN; i++) {
        if (!bs_seen_t[i].h)
            continue;
        if (bs_seen_t[i].x == x && bs_seen_t[i].y == y && bs_seen_t[i].w == w && bs_seen_t[i].h == h) {
            if (bs_seen_t[i].hash == hash)
                return 1;
            slot = i;
        } else if (x < bs_seen_t[i].x + bs_seen_t[i].w && bs_seen_t[i].x < x + w &&
                   y < bs_seen_t[i].y + bs_seen_t[i].h && bs_seen_t[i].y < y + h)
            bs_seen_t[i].h = 0;                      /* (drawn over: sent again next time) */
    }
    if (slot == BS_SEEN)
        slot = bs_seen_n++ % BS_SEEN;
    bs_seen_t[slot].x = (uint8_t)x, bs_seen_t[slot].y = (uint8_t)y, bs_seen_t[slot].w = (uint8_t)w, bs_seen_t[slot].h = (uint8_t)h;
    bs_seen_t[slot].hash = hash;
    return 0;
}
static void bs_seen_forget(void)
{
    uint32_t i;
    for (i = 0; i < BS_SEEN; i++)
        bs_seen_t[i].h = 0;
}

static void bs_drain(void);                      /* (editor.c: send what is queued, while there is no room) */
static inline uint32_t bs_hash(uint32_t c) { return ((c >> 11) * 3u + ((c >> 5) & 63u) * 5u + (c & 31u) * 7u) & 63u; }
static void bs_u14(uint32_t k, uint32_t v)
{
    bs_m[k] = (uint8_t)(v & 127u);
    bs_m[k + 1u] = (uint8_t)(v >> 7 & 127u);
}
/* a whole message into the queue (its length first, 2 bytes); no room: dropped, the screen redrawn later */
static void bs_put(const uint8_t *m, uint32_t n)
{
    uint32_t i;
    if (!bs.lost && bs.full && BS_Q - (bs.qw - bs.qr) < n + 2u)
        bs_drain();                                  /* (a whole redraw: the UI waits for the cable, never the sound) */
    if (bs.lost || BS_Q - (bs.qw - bs.qr) < n + 2u) {
        bs.lost = 1;
        return;
    }
    bs_q[bs.qw++ % BS_Q] = (uint8_t)n;
    bs_q[bs.qw++ % BS_Q] = (uint8_t)(n >> 8);
    for (i = 0; i < n; i++)
        bs_q[bs.qw++ % BS_Q] = m[i];
}
static void bs_begin(uint32_t x, uint32_t y, uint32_t w)
{
    uint32_t i;
    for (i = 0; i < BS_CACHE; i++)
        bs_cache[i] = 0;
    bs_k = 13u;
    bs_prev = 0;
    bs_run = 0;
    bs_x = x, bs_y = y, bs_w = w, bs_rows = 0;
}
static void bs_run_out(void)
{
    while (bs_run > 32u) {                           /* 0110nnnn b: 33..2080 */
        uint32_t r = bs_run > 2080u ? 2080u : bs_run, c = r - 33u;
        bs_m[bs_k++] = (uint8_t)(0x60u | c >> 7);
        bs_m[bs_k++] = (uint8_t)(c & 127u);
        bs_run -= r;
    }
    if (bs_run)
        bs_m[bs_k++] = (uint8_t)(0x40u | (bs_run - 1u));   /* 010nnnnn: 1..32 */
    bs_run = 0;
}
static void bs_end(void)
{
    if (!bs_rows)
        return;
    bs_run_out();
    bs_m[0] = 0xF0, bs_m[1] = 0x7D, bs_m[2] = 'B', bs_m[3] = 'S', bs_m[4] = 2;
    bs_u14(5, bs_x), bs_u14(7, bs_y), bs_u14(9, bs_w), bs_u14(11, bs_rows);
    bs_m[bs_k++] = 0xF7;
    bs_put(bs_m, bs_k);
    bs.sent = 1;
    bs_rows = 0;
}
static void bs_px(uint32_t c)                        /* one pixel into the message */
{
    uint32_t i;
    if (c == bs_prev) {
        bs_run++;
        return;
    }
    bs_run_out();
    i = bs_hash(c);
    if (bs_cache[i] == c)
        bs_m[bs_k++] = (uint8_t)i;
    else {
        bs_cache[i] = (uint16_t)c;
        bs_m[bs_k++] = (uint8_t)(0x70u | c >> 14);
        bs_m[bs_k++] = (uint8_t)(c >> 7 & 127u);
        bs_m[bs_k++] = (uint8_t)(c & 127u);
    }
    bs_prev = c;
}
/* a rectangle drawn: w x h at x, y; its pixels px (the panel's byte order, as the canvases hold them), or one colour c
 * (px 0, as RGB565). Whole rows to a message while they fit; a row too long for one: in pieces of it, a row each */
static void bs_capture(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px, uint32_t c)
{
    uint32_t r, i;
    if (!bs.on || bs.lost || !w || !h || bs_seen(x, y, w, h, px, c))
        return;
    bs_begin(x, y, w);
    for (r = 0; r < h; r++) {
        uint32_t k0 = bs_k, prev0 = bs_prev, run0 = bs_run, worst;
        uint16_t c0[BS_CACHE];
        for (i = 0; i < BS_CACHE; i++)
            c0[i] = bs_cache[i];
        for (i = 0; i < w; i++) {
            bs_px(px ? (uint32_t)(px[r * w + i] >> 8 | (px[r * w + i] & 0xFFu) << 8) : c);
            if (bs_k + 4u > BS_MSG)
                break;
        }
        worst = bs_k + 2u * (bs_run / 2080u + 1u) + 1u;
        if (i == w && worst <= BS_MSG) {             /* the row fits: on with the next */
            bs_rows++;
            continue;
        }
        bs_k = k0, bs_prev = prev0, bs_run = run0;   /* it doesn't: what fits goes out, the row again */
        for (i = 0; i < BS_CACHE; i++)
            bs_cache[i] = c0[i];
        bs_end();
        bs_begin(x, y + r, w);
        for (i = 0; i < w; i++) {
            bs_px(px ? (uint32_t)(px[r * w + i] >> 8 | (px[r * w + i] & 0xFFu) << 8) : c);
            if (bs_k + 2u * (bs_run / 2080u + 1u) + 6u > BS_MSG) {   /* full: this much of the row, then the rest */
                bs_w = i + 1u - (bs_x - x);
                bs_rows = 1;
                bs_end();
                bs_begin(x + i + 1u, y + r, w - i - 1u);
            }
        }
        if (bs_x - x < w) {                          /* (the row's last piece; the next rows a message of their own) */
            bs_w = w - (bs_x - x);
            bs_rows = 1;
            bs_end();
        }
        bs_begin(x, y + r + 1u, w);
    }
    bs_end();
}
/* a viewer's hello (the SysEx's bytes between F0 and F7): 1 when it was one */
static int bs_hello(const uint8_t *p, uint32_t n, uint32_t now)
{
    if (n < 4u || p[0] != 0x7Du || p[1] != 'B' || p[2] != 'S' || p[3] != 0u)
        return 0;
    if (!bs.on || (n >= 6u && (p[5] & 1u)))
        bs.all = 1;                                  /* (everything again: the UI redraws it all) */
    bs.on = 1;
    bs.info = 1;
    bs.heard = now;
    return 1;
}
/* the next message to send (0: none): INFO, then the queue, then a SYNC once it ran dry. Stops after BS_TIMEOUT */
static uint32_t bs_next(uint32_t now, uint8_t *out)
{
    uint32_t n, i;
    if (!bs.on)
        return 0;
    if (now - bs.heard >= BS_TIMEOUT) {
        bs.on = 0;
        bs.qr = bs.qw;
        bs.lost = bs.full = 0;
        bs_seen_forget();
        return 0;
    }
    if (bs.info) {
        static const uint8_t INFO[] = {0xF0, 0x7D, 'B', 'S', 1, 2, 240u & 127u, 240u >> 7, 240u & 127u, 240u >> 7, 0, 0xF7};
        bs.info = 0;
        for (i = 0; i < sizeof INFO; i++)
            out[i] = INFO[i];
        return sizeof INFO;
    }
    if (bs.qr != bs.qw) {
        n = bs_q[bs.qr++ % BS_Q];
        n |= (uint32_t)bs_q[bs.qr++ % BS_Q] << 8;
        for (i = 0; i < n; i++)
            out[i] = bs_q[bs.qr++ % BS_Q];
        return n;
    }
    if (bs.sent) {
        static const uint8_t SYNC[] = {0xF0, 0x7D, 'B', 'S', 3, 0xF7};
        bs.sent = 0;
        bs.full = 0;                                 /* (a whole redraw is out: back to the paced stream) */
        for (i = 0; i < sizeof SYNC; i++)
            out[i] = SYNC[i];
        return sizeof SYNC;
    }
    return 0;
}
/* the queue ran dry after a message found no room, or a viewer wants all of it: 1 = redraw the whole screen now */
static int bs_redraw_due(uint32_t now)
{
    if (bs.on && (bs.all || (bs.lost && bs.qr == bs.qw && now - bs.redrawn >= BS_REDRAW_MS))) {
        bs.all = 0;
        bs.lost = 0;
        bs.full = 1;
        bs.redrawn = now;
        bs_seen_forget();                            /* (all of it goes, as drawn) */
        return 1;
    }
    return 0;
}
#else
static void bs_capture(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px, uint32_t c)
{
    (void)x, (void)y, (void)w, (void)h, (void)px, (void)c;
}
#endif
