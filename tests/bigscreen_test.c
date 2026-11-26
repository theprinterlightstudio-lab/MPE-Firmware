/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork, Big Screen (firmware/src/bigscreen.c): what lcd_fill / lcd_blit draw, coded as RECT messages, read back by
 * FM Buddy's own viewer (tests/third_party/bigscreen.h, MIT, David Konsumer) gives the same pixels; nothing is coded
 * before a hello or after the timeout; INFO first, SYNC after; every message fits the USB SysEx queue (BS_MSG); a
 * queue too small for a big redraw is sent on (bs_drain) instead of losing it */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#define BS_NO_DEVICE
#define BIGSCREEN_IMPLEMENTATION
#include "third_party/bigscreen.h"
#undef BS_MSG
#undef BS_TIMEOUT
#undef BS_CACHE
#define bs_hash fw_bs_hash
#include "../firmware/src/bigscreen.c"
#undef bs_hash

static uint16_t ref[240 * 240];                       /* what the panel shows */
static uint16_t seen[240 * 240];                      /* what the viewer has */
static bs_view view;
static uint32_t now_ms, msgs, longest, drains, frames, infos;

static void take(const uint8_t *m, uint32_t n)
{
    bs_rect r;
    int k;
    msgs++;
    longest = n > longest ? n : longest;
    k = bs_view_sysex(&view, m, n, &r);
    frames += k == BS_FRAME;
    infos += k == BS_INFO;
}
static void pump(void)
{
    uint8_t m[BS_MSG + 8u];
    uint32_t n;
    while ((n = bs_next(now_ms, m)) != 0u)
        take(m, n);
}
static void bs_drain(void)
{
    uint8_t m[BS_MSG + 8u];
    uint32_t n;
    drains++;
    while (bs.qw - bs.qr > BS_Q / 2u && (n = bs_next(now_ms, m)) != 0u)
        take(m, n);
}
static uint16_t sw(uint16_t c) { return (uint16_t)(c >> 8 | c << 8); }
static void fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            ref[(y + j) * 240u + x + i] = c;
    bs_capture(x, y, w, h, 0, c);
}
static void blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            ref[(y + j) * 240u + x + i] = sw(px[j * w + i]);
    bs_capture(x, y, w, h, px, 0);
}
static int check(const char *what, int ok)
{
    printf("bigscreen: %-70s %s\n", what, ok ? "ok" : "FAIL");
    return !ok;
}
int main(void)
{
    static uint16_t px[240 * 120];
    uint8_t hello[BS_HELLO_MAX];
    uint32_t i, n;
    int bad = 0;
    bs_view_init(&view, seen, 240, 240);
    fill(0, 0, 240, 240, 0x1234);
    pump();
    bad += check("no viewer: nothing coded, nothing sent", bs.qw == 0u && msgs == 0u);

    n = bs_view_hello(&view, now_ms, hello);           /* the viewer's hello (F0 .. F7; the frame is without them) */
    bad += check("a viewer's hello is taken, a redraw of everything due",
                 bs_hello(hello + 1, n - 2u, now_ms) && bs_redraw_due(now_ms) && !bs_redraw_due(now_ms));
    fill(0, 0, 240, 240, 0x0841);                      /* the redraw: a background, a noisy picture, text-like strips */
    srand(7);
    for (i = 0; i < 240u * 120u; i++)
        px[i] = sw((uint16_t)(i % 7u == 0u ? rand() : (i / 240u) * 97u));
    blit(0, 0, 240, 120, px);
    for (i = 0; i < 240u * 120u; i++)
        px[i] = sw((uint16_t)rand());                  /* (the worst: every pixel another colour) */
    blit(0, 120, 240, 120, px);
    fill(10, 30, 50, 4, 0xF800);
    fill(239, 239, 1, 1, 0x07E0);
    pump();
    bad += check("INFO first (240 x 240), then the pixels: the viewer's screen == the panel",
                 infos == 1u && view.w == 240 && view.h == 240 && !memcmp(ref, seen, sizeof ref));
    bad += check("every message fits the SysEx queue (BS_MSG bytes)", longest <= BS_MSG);
    bad += check("a redraw bigger than the queue is sent on, nothing lost, SYNC after", drains > 0u && !bs.lost && frames >= 1u);
    printf("bigscreen:   %u messages, the longest %u bytes, %u drains\n", (unsigned)msgs, (unsigned)longest, (unsigned)drains);
    bad += check("the whole redraw out: back to the paced stream", !bs.full);

    n = msgs;                                          /* the same card drawn again: nothing sent */
    for (i = 0; i < 60u * 40u; i++)
        px[i] = sw((uint16_t)((i % 60u) / 6u * 2113u));   /* (a card: bands of a few colours) */
    blit(20, 40, 60, 40, px);
    pump();
    n = msgs - n;
    {
        uint32_t m0 = msgs;
        blit(20, 40, 60, 40, px);
        pump();
        bad += check("a rectangle drawn again with the same pixels is not sent again", n > 0u && msgs == m0);
        fill(30, 50, 10, 10, 0xF800);                  /* drawn over: the card again is sent, the viewer == the panel */
        blit(20, 40, 60, 40, px);
        pump();
        bad += check("drawn over in between: sent again, the viewer == the panel", msgs > m0 + 1u && !memcmp(ref, seen, sizeof ref));
    }

    now_ms += BS_TIMEOUT + 1u;                         /* no hello for 3 s: it stops */
    pump();
    n = bs.qw;
    fill(0, 0, 8, 8, 0xFFFF);
    bad += check("no hello for 3 s: stopped, nothing more coded", !bs.on && bs.qw == n);
    printf(bad ? "BIGSCREEN TEST FAILED\n" : "bigscreen test passed\n");
    return bad != 0;
}
