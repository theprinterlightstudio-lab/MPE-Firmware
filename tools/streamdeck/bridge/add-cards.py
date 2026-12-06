#!/usr/bin/env python3
"""ARBI MPE 1: give a Felucca-family firmware's Virtual device the four knob cards for the Stream Deck dials.
   python3 add-cards.py FIRMWARE_ROOT        (the folder with firmware/src and web/emu)
Changes three files, each once (a second run finds its marks and leaves them):
  firmware/src/ui_draw.c  draw_column(): a WEB_CARD(...) hook, only built where WEB_CARD is defined (the web build)
  web/emu/felucca_web.c   web_card[4] + WEB_CARD before ui_draw.c; exports web_cards / web_cards_gen
  web/emu/worklet.js      sends msg.cards when they change
The FM-1 build (no WEB_CARD) is unchanged. Then rebuild the Virtual device: sh web/emu/build.sh"""
import os, re, sys

MARK = "ARBI-SD-CARDS"

def rw(path, fn):
    s = open(path, encoding="utf-8", newline="").read()
    if MARK in s:
        print(path + ": already has the cards"); return
    t = fn(s)
    if t == s:
        raise SystemExit(path + ": place not found, nothing changed")
    open(path, "w", encoding="utf-8", newline="").write(t)
    print(path + ": cards added")

def ui_draw(s):
    m = re.search(r"\nstatic void draw_column\(uint32_t c, const char \*label, const char \*val, const char \*unit, uint16_t vc,\s*\n\s*int32_t ratio, uint32_t icon\)\s*\n\{\n", s)
    if not m:
        return s
    hook = ("#ifdef WEB_CARD   /* " + MARK + ": the Stream Deck dials (web build only) */\n"
            "    WEB_CARD(c, label, val, str_eq(unit, label) ? \"\" : unit, ratio, vc == T_DIM);\n"
            "#endif\n")
    return s[:m.end()] + hook + s[m.end():]

def web_c(s):
    inc = '#include "../../firmware/src/ui_draw.c"'
    i = s.find(inc)
    if i < 0:
        return s
    block = ("/* " + MARK + ": the four knob cards as draw_column draws them, for the Stream Deck dials (worklet: msg.cards) */\n"
             "static struct web_card_s { char label[16], val[16], unit[12]; int32_t ratio, dim, gen; } web_card[4];\n"
             "static int32_t web_card_gen;\n"
             "static void web_card_put(uint32_t c, const char *l, const char *v, const char *u, int32_t r, int dim)\n"
             "{\n"
             "    struct web_card_s *k = &web_card[c & 3u], o = *k;\n"
             "    str_cpy(k->label, l, sizeof k->label);\n"
             "    str_cpy(k->val, v, sizeof k->val);\n"
             "    str_cpy(k->unit, u, sizeof k->unit);\n"
             "    k->ratio = r;\n"
             "    k->dim = dim;\n"
             "    if (memcmp(&o, k, sizeof o))\n"
             "        k->gen = ++web_card_gen;\n"
             "}\n"
             "#define WEB_CARD(c, l, v, u, r, d) web_card_put(c, l, v, u, r, d)\n")
    s = s[:i] + block + s[i:]
    j = s.find("#define EXPORT __attribute__((used, visibility(\"default\")))")
    if j < 0:
        return s
    j = s.find("\nEXPORT ", j) + 1                    # (before the first export: after any "#undef __attribute__")
    if j <= 0:
        return s
    ex = ("EXPORT struct web_card_s *web_cards(void) { return web_card; }   /* " + MARK + ": 4 x 56 B: label 16, val 16, unit 12, ratio, dim, gen */\n"
          "EXPORT int32_t web_cards_gen(void) { return web_card_gen; }\n")
    return s[:j] + ex + s[j:]

def worklet(s):
    m = re.search(r"\n(\s*)if \(msg\.leds \|\| msg\.fb \|\| msg\.sectors \|\|", s)
    if not m:
        return s
    ind = m.group(1)
    block = (f"\n{ind}if (ex.web_cards && ex.web_cards_gen() !== this.sentCards) {{   // {MARK}: the four knob cards (Stream Deck dials)\n"
             f"{ind}  this.sentCards = ex.web_cards_gen();\n"
             f"{ind}  const cb = new Uint8Array(ex.memory.buffer, ex.web_cards(), 4 * 56), cd = new DataView(ex.memory.buffer, ex.web_cards(), 4 * 56);\n"
             f"{ind}  const str = (o, n) => {{ let t = \"\"; for (let i = 0; i < n && cb[o + i]; i++) t += String.fromCharCode(cb[o + i]); return t; }};\n"
             f"{ind}  msg.cards = [0, 1, 2, 3].map((c) => ({{ label: str(c * 56, 16), val: str(c * 56 + 16, 16), unit: str(c * 56 + 32, 12),\n"
             f"{ind}                                         ratio: cd.getInt32(c * 56 + 44, true), dim: cd.getInt32(c * 56 + 48, true) }}));\n"
             f"{ind}}}")
    s = s[:m.start()] + block + s[m.start():]
    s = re.sub(r"if \(msg\.leds \|\| msg\.fb \|\| msg\.sectors \|\|", "if (msg.leds || msg.fb || msg.cards || msg.sectors ||", s, count=1)
    return s

def main(root):
    rw(os.path.join(root, "firmware/src/ui_draw.c"), ui_draw)
    rw(os.path.join(root, "web/emu/felucca_web.c"), web_c)
    rw(os.path.join(root, "web/emu/worklet.js"), worklet)

if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(__doc__); sys.exit(2)
    main(sys.argv[1])
