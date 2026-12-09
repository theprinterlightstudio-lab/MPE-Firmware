#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ARBI MPE 1: SLOOP 2.8.5's factory sounds for the engines both firmwares share (Dec 2026, Arbi's pick).
Reads SLOOP's firmware/src/eng_*.c and writes firmware/src/sloop_presets.h:
  SLOOP_<ENG>_A  the rows that replace ours in place (our preset numbers are stored: favourites, SAVE in place,
                 projects), SLOOP_<ENG>_B the rest, appended after everything we already have (E2, VOICE);
  SLOOP_<ENG>_CAT_A / _B their categories (category.c letters);
  SLOOP_XP_INIT  each sound's extra parameters (SLOOP preset_t.x): engine, preset, count, (P_* id, value) pairs.
Patterns: a hint by category (pat_of). Not taken: TRANS (ours keeps TRANS as the track's own: a bass would leave the next sound 2 octaves down),
LFO -> pitch (MPE: the Seaboard's vibrato; Arbi heard wobble), the arp (ours: the track's).
GRAIN's SRC is remapped to our sample sets (SLOOP has more).
  python3 tools/sloop_presets.py <sloop>/firmware/src"""
import re
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "firmware/src/sloop_presets.h"
# SLOOP file, our engine number, our preset count that SLOOP's rows replace in place, the index the rest start at
ENG = [("analog", "ANALOG", 0, 12, None), ("phase", "PHASE", 2, 6, None), ("lofi", "LOFI", 3, 5, None),
       ("formant", "FORMANT", 5, 4, 10), ("trio", "TRIO", 6, 5, None), ("drawbar", "WHEEL", 7, 5, None),
       ("grain", "GRAIN", 8, 4, None), ("phys", "PHYS", 9, 9, None), ("noise", "NOISE", 11, 4, None)]
ANALOG_E2_END = 40                          # ANALOG: 12 + the 28 Equator2-style sounds (e2_presets.h)
DROP = {"P_TRANS", "P_LD_PIT"}
GRAIN_SRC = {0: 0, 1: 0, 2: 0, 3: 3, 4: 2, 5: 2}  # SLOOP PIANO BASS VIBES HORNS STRGS FLUTE -> PIANO PIANO PIANO SAX FLUTE FLUTE
CAT = [  # first match wins: B BASS, L LEAD, P PAD, U PLUCK, K KEYS, F FX
    ("F", "WIND RAIN ARCADE METAL OCEAN VINYL HISS RISER NZ BITCRUSH RADIO CHIP NOISE SCRATCH"),
    ("B", "BASS 808 ACID REESE WOBBLE BOOM"),
    ("P", "PAD STR CHOIR OOH CLOUD HAZE DUST SHIMMER DRONE FREEZE ATMOS ENSEMBLE BOWED BOW TANPURA BOWL STRING"),
    ("K", "ORGAN ORGN GOSPEL B3 CHAPEL KEYS RHODES EP PNO PIANO CLAV WURLI ACCORDION"),
    ("U", "PLUCK BELL MARIMBA KALIMBA HARP GTR KOTO BANJO SITAR CHIMES BAR PAN THUMB DRUM TOMS TABLA CONGA "
          "TIMPANI BLOCK MUSIC GLOCK CELESTA XYLO"),
    ("L", "LEAD STAB BRASS HOOVER SYNC TALKBOX HARMONICA ROBOT FLUTE BEEP ARP POLY CHORD"),
]


FIX = {"PAN FLUTE": "L", "SUPERSAW": "L", "CZ RESO": "L", "REGGAE ORG": "K", "STR PLUCK": "U", "THUMB PNO": "U",
       "CHIP CHORD": "L", "G-FUNK LD": "L", "HAND DRUM": "D", "MEMB TOMS": "D", "TABLA": "D", "CONGA": "D",
       "TIMPANI": "D", "WOOD BLOCK": "D", "NZ SNARE": "D"}


def cat_of(name):
    if name in FIX:
        return FIX[name]
    w = name.replace("-", " ").split()
    for c, keys in CAT:
        for k in keys.split():
            if any(x.startswith(k) for x in w):
                return c
    return "O"


PAT_OF = {"B": 2, "L": 4, "P": 5, "U": 3, "K": 6, "F": 5, "D": 12, "O": 4}   # engines.c PATTERNS: OFFBEAT LEAD PAD ..


def pat_of(name, cat):   # the suggested pattern (preset_t.pat, a hint: SEQ > PATTERNS' pick), as ours had
    if "ACID" in name:
        return 1
    if "ARP" in name:
        return 13
    if "BELL" in name or "CHIMES" in name:
        return 7
    return PAT_OF[cat]


ROW = re.compile(r'^    \{"([^"]*)",\s*\{([^}]*)\},\s*\{([^}]*)\},\s*(-?\d+),\s*(\d),\s*FX\(([^)]*)\)(.*)\},\s*(?:/\*.*)?$')


def rows_of(src, eng):
    out, lines, cur = [], [], None
    for line in (src / f"eng_{eng}.c").read_text().splitlines():   # (a row may go on over more lines)
        if cur is not None:
            cur += " " + line.strip()
        elif line.startswith('    {"'):
            cur = line
        else:
            continue
        if re.search(r"\},\s*(/\*.*\*/)?\s*$", cur):
            lines.append(cur)
            cur = None
    for line in lines:
        m = ROW.match(line)
        if not m:
            if line.startswith('    {"'):
                raise SystemExit(f"{eng}: cannot read {line}")
            continue
        name, e, env, fenv, mono, fx, rest = m.groups()
        xp = re.search(r"XP\(([^)]*)\)", rest)
        pairs = []
        if xp:
            t = [s.strip() for s in xp.group(1).split(",")]
            for i in range(0, len(t), 2):
                pid = t[i].replace("+ 1", "").strip()
                if pid not in DROP:
                    pairs.append((pid, int(t[i + 1])))
            if not any(pid.startswith("P_LD_") for pid, _ in pairs):   # (an LFO that moves nothing now)
                pairs = [(pid, v) for pid, v in pairs if pid not in ("P_LRATE", "P_LFADE")]
        e = [s.strip() for s in e.split(",")]
        if eng == "grain":
            e[0] = str(GRAIN_SRC[int(e[0])])
        out.append(dict(name=name, e=e, env=env.replace(" ", "").replace(",", ", "), fenv=fenv, mono=mono,
                        fx=fx, x=pairs, arp="ARP(" in rest))
    return out


def main(src):
    src = Path(src)
    L = ["/* generated by tools/sloop_presets.py from SLOOP 2.8.5 (GPL-3.0, Felucca based): its factory sounds for the",
         " * engines ARBI MPE 1 shares with it. _A replaces our first presets in place, _B is appended (stored preset",
         " * numbers stay valid). Included by engines.c before the engines */", "#pragma once", ""]
    xp = []
    for f, tag, en, k, at in ENG:
        r = rows_of(src, f)
        a, b = r[:k], r[k:]
        start_b = at if at is not None else (ANALOG_E2_END if tag == "ANALOG" else k)
        for part, rs, base in (("A", a, 0), ("B", b, start_b)):
            L.append(f"#define SLOOP_{tag}_{part} \\")
            for i, p in enumerate(rs):
                L.append(f'    {{"{p["name"]}", {{{", ".join(p["e"])}}}, {{{p["env"]}}}, {p["fenv"]}, {p["mono"]}, '
                         f'FX({p["fx"]}), PAT({pat_of(p["name"], cat_of(p["name"]))})}}, \\')
                if p["x"]:
                    xp.append((en, base + i, p["x"], p["name"]))
            L.append("")
            L.append(f"#define SLOOP_{tag}_N{part} {len(rs)}u")
            L.append(f'#define SLOOP_{tag}_CAT_{part} "{"".join(cat_of(p["name"]) for p in rs)}"   /* '
                     + ", ".join(p["name"] for p in rs) + " */")
        L.append("")
    L.append("/* engine, preset, n, then n (P_* id, value) pairs: SLOOP's extra parameters (glide, LFO, voice mode) */")
    L.append("#define SLOOP_XP_INIT \\")
    for en, pi, pairs, name in xp:
        L.append(f"    {en}, {pi}, {len(pairs)}, " + ", ".join(f"{pid}, {v}" for pid, v in pairs) + f",   /* {name} */ \\")
    L.append("")
    OUT.write_text("\n".join(L) + "\n")
    print(f"{OUT}: {sum(1 for l in L if l.startswith('    {'))} presets, {len(xp)} with extras")


if __name__ == "__main__":
    main(sys.argv[1])
