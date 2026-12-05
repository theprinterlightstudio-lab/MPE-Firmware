#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ARBI MPE 1: ROLI Equator2 presets (your own installed copy) -> an audit and factory sounds for the firmware.

  tools/eq2_to_arbi.py PRESET_DIR [--audit docs/EQUATOR2_AUDIT.md] [--json build/eq2_audit.json]
                       [--header firmware/src/e2_presets.h] [--names tools/eq2_names.json] [--min 70]

PRESET_DIR: Equator2's "Factory Library" (or a copy). Only the MPE presets (folders named MPE) are read.

Each preset is read (XML, by pattern), classified and scored for how much of it ARBI MPE 1 can carry:

  sources  wave (basic shapes or a wavetable), sample (a sampled analog oscillator, or an acoustic instrument),
           noise, granular; FM between the wave sources
  filters  the two main filters (type, cutoff, resonance, drive), their routing
  envs     the amp envelope; envelopes 2..5, LFOs, Math, Multi-mod (how much modulation there is)
  touch    STRIKE GLIDE SLIDE PRESS LIFT: each one's routings (straight, or through a Math block) and its curve

The sounds that score at least --min become factory presets in --header: M1 (engine 14) or, when the sound leans on a
resonant / band-pass / high-pass filter, ANALOG (engine 0). Each carries, beyond the preset_t values (E0..E7, the amp
ADSR, ENV > FILTER, MONO, the FX sends), an extra record (e2_extra_t): parameters a preset_t has no room for (filter
TYPE, LFO, GLIDE, the INSERT, the matrix slots), the sound's own STRIKE..LIFT curves (core.h's 24-byte layout, DEPTH
bytes 21..23 left 0) and where each gesture goes (EDIT > GESTURES: DEFAULT with an amount, or a matrix destination).

Nothing of ROLI's is copied but numbers: the firmware names come from --names (your own), else KIND + a number. The
audit names the Equator2 preset each one came from (a reference for you; ref/ and build/ stay out of git).
"""
import argparse, collections, json, pathlib, re

# ------------------------------------------------------------------ reading ---
P = re.compile(r'<PARAM\s+id="([^"]*)"\s+value="([^"]*)"')
C = re.compile(r'<CONNECTION\s+source="([^"]*)"\s+dest="([^"]*)"\s+weight="([^"]*)"')
GEST = ("STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT")              # core.h GEST_STRIKE .. GEST_LIFT
GSRC = {"Strike": "STRIKE", "Glide": "GLIDE", "Slide": "SLIDE", "Press": "PRESS", "Lift": "LIFT"}
FX_KIND = {1: "crush", 2: "dist", 3: "eq", 4: "chorus", 5: "delay", 6: "delay", 7: "delay", 8: "reverb", 9: "reverb",
           10: "filter", 11: "comp", 12: "dist", 13: "flanger", 14: "phaser"}   # Equator2 Effect N Type (from its params)


def fl(p, k, d=0.0):
    try:
        return float(p.get(k, d))
    except ValueError:
        return d


def dest_kind(d, fxt):
    n, _, i = d.rpartition(":")
    i = int(i) if i.isdigit() else -1
    if n == "Amp Envelope":
        return {0: "amp attack", 1: "amp decay", 2: "amp sustain", 3: "amp release", 4: "level"}.get(i, "amp env")
    if n.startswith("Output Mixer") or "Mixer Gain" in n:
        return "level"
    if re.match(r"(Source \d )?Filter( \d)?$", n):
        return {0: "cutoff", 1: "resonance", 2: "drive"}.get(i, "filter other")
    if re.match(r"Source \d$", n):
        return {0: "level", 1: "pitch", 2: "pitch", 3: "pan"}.get(i, "timbre")
    if n.startswith("LFO"):
        return {0: "lfo rate", 1: "lfo depth"}.get(i, "lfo")
    if n.startswith("Envelope"):
        return "env depth" if i == 4 else "env time" if i in (0, 1, 3) else "env sustain" if i == 2 else "env"
    if n.startswith("Effect"):
        k = FX_KIND.get(fxt.get(n.split()[1], 0), "fx")
        return "fx " + k
    if n.startswith("Math"):
        return "math"
    if n.startswith("Multi-mod"):
        return "multimod"
    return n


def curve_nodes(s, tag):
    m = re.search(rf"<{tag}>(.*?)</{tag}>", s, re.S)
    if not m:
        return []
    return [(float(a), float(b), float(c or 0)) for a, b, c in
            re.findall(r'<NODE\s+x="([^"]+)"\s+y="([^"]+)"(?:\s+coef="([^"]+)")?', m.group(1))]


def parse(path):
    s = path.read_text(errors="replace")
    p = dict(P.findall(s))
    head = re.search(r'<EQUATOR_PRESET[^>]*?tags="([^"]*)"[^>]*?description="([^"]*)"', s, re.S)
    tags = [t for t in (head.group(1).split(",") if head else []) if t]
    fxt = {str(i): int(fl(p, f"Effect {i} Type")) for i in range(1, 13)}
    conns = [(a.split(":")[0], b, float(w)) for a, b, w in C.findall(s) if float(w) != 0.0]
    mods = {m.group(1): m.group(2) for m in re.finditer(r'<MODULE(\d)>\s*<INSTRUMENT[^>]*name="([^"]*)"', s)}
    wts = {m.group(1): (m.group(3) or m.group(2)) for m in re.finditer(r'<SLOT(\d) id="([^"]*)"(?: name="([^"]*)")?', s)}
    srcs = []
    for i in range(1, 7):
        on = fl(p, f"Source {i} Enabled") >= .5 and fl(p, f"Source {i} Mute") < .5
        if not on or (fl(p, f"Source {i} Level") < .03 and not any(b == f"Source {i}:0" for a, b, w in conns)):
            continue
        t = int(fl(p, f"Source {i} Type"))
        kind = {0: "wave", 1: "sample", 2: "noise", 3: "granular"}.get(t, "?")
        name = mods.get(str(i - 1), "") if kind in ("sample", "granular") else wts.get(str(i - 1), "") if kind == "wave" else ""
        fm = (fl(p, f"Source {i} FM Source Amount 1") + fl(p, f"Source {i} FM Source Amount 2")) if fl(p, "FMEnabled") >= .5 else 0
        srcs.append(dict(i=i, kind=kind, name=name, level=round(fl(p, f"Source {i} Level"), 3),
                         coarse=round(fl(p, f"Source {i} Coarse") * 48), fine=round(fl(p, f"Source {i} Fine"), 3),
                         wtpos=round(fl(p, f"Source {i} Wavetable Position", fl(p, f"Source {i} Oscillator Wavetable Position")), 3),
                         pw=round(fl(p, f"Source {i} Wavetable Pulse Width", fl(p, f"Source {i} Oscillator Pulse Width", .25)), 3),
                         unison=fl(p, f"Source {i} Wavetable Unison") + fl(p, f"Source {i} Oscillator Unison"),
                         fm=round(fm, 3)))
    filters = []
    for i in (1, 2):
        if fl(p, f"Filter {i} Enabled") >= .5:
            filters.append(dict(i=i, type=int(fl(p, f"Filter {i} Type")), cut=round(fl(p, f"Filter {i} Cutoff"), 3),
                                res=round(fl(p, f"Filter {i} Resonance"), 3), drive=round(fl(p, f"Filter {i} Drive"), 3),
                                ktr=round(fl(p, f"Filter {i} Keytracking"), 3)))
    env = [round(fl(p, "Amp Envelope " + k, d), 3) for k, d in (("Attack", 0), ("Decay", .3), ("Sustain", 1), ("Release", .2))]
    via = collections.defaultdict(list)
    for a, b, w in conns:
        if a.startswith("Math"):
            via[a].append((b, w))
    gest = collections.defaultdict(list)
    for a, b, w in conns:
        g = GSRC.get(a.split(" ")[0])
        if not g:
            continue
        if b.startswith("Math"):
            for b2, w2 in via.get(b.split(":")[0], []):
                gest[g].append((dest_kind(b2, fxt), round(w * w2 * 2, 3), b2))   # (a Math block between: its scale)
        else:
            gest[g].append((dest_kind(b, fxt), round(w, 3), b))
    used = lambda pre: sorted({a for a, b, w in conns if a.startswith(pre)})
    env2_cut = sum(w for a, b, w in conns if a.startswith("Envelope 2") and dest_kind(b, fxt) == "cutoff")
    lfo1 = dict(rate=round(fl(p, "LFO 1 Frequency"), 3), shape=int(fl(p, "LFO 1 Wave Shape")),
                level=round(fl(p, "LFO 1 Level"), 3),   # its depth with no macro / wheel up (theirs: 0 = off)
                **{k: max((w for a, b, w in conns if a == "LFO 1" and dest_kind(b, fxt) == d), key=abs, default=0.0)
                   * fl(p, "LFO 1 Level") for k, d in (("pitch", "pitch"), ("cut", "cutoff"), ("timbre", "timbre"))})
    curves = {g: curve_nodes(s, g + "0") for g in GEST}
    return dict(name=path.stem, designer=path.parts[-3], tags=tags, srcs=srcs, filters=filters, env=env,
                gest={k: v for k, v in gest.items()}, env2_cut=round(env2_cut, 3), lfo1=lfo1, curves=curves,
                mods=dict(env=len(used("Envelope ")), lfo=len(used("LFO ")), math=len(used("Math ")),
                          mm=len(used("Multi-mod")), rnd=len(used("Note On Randomise"))),
                fx=sorted({FX_KIND.get(int(fl(p, f"Effect {i} Type")), "?") for i in range(1, 13)
                           if fl(p, f"Effect {i} Enabled") >= .5 and fl(p, f"Effect {i} Type") > 0}),
                voice=int(fl(p, "Voice Mode")), porta=round(fl(p, "Portamento Duration"), 3),
                fm_on=fl(p, "FMEnabled") >= .5, routing=int(fl(p, "Filter Routing Type")))


# --------------------------------------------------------------- judging ---
BASIC = {"sine": 0, "triangle": 42, "sawtooth": 85, "square": 127, "pulse": 127, "Digital": 85}
SYNTH = re.compile(r"^(Pro One|OBXa|JU6|SH-2|Mini700|Super JX|MiniStar|MS20|Arp Solina|VP330)", re.I)
KINDS = [("pluck", r"guitar|harp|koto|sitar|dulcimer|pizz|lute|oud|banjo|mandolin|kalimba|marimba|mallet|vibra|glock|bell|xylo|santur"),
         ("choir", r"choir|vox|voice|ahh|ohh"), ("wind", r"flute|clarinet|chalumeau|oboe|sax|nadaswaram|duduk|shakuhachi|whistle"),
         ("brass", r"trumpet|trombone|horn|tuba|brass"), ("strings", r"string|violin|viola|cello|legato"),
         ("keys", r"piano|rhodes|organ|clav|wurli")]
DEFAULT_COVERS = {"STRIKE": {"level", "env depth", "cutoff", "amp attack"}, "GLIDE": {"pitch"},
                  "SLIDE": {"cutoff", "drive", "resonance"}, "PRESS": {"level", "cutoff", "amp sustain", "env sustain", "drive"},
                  "LIFT": {"amp release", "env time", "cutoff", "level"}}
MAPPABLE = {"level", "pitch", "cutoff", "resonance", "drive", "timbre", "lfo rate", "lfo depth", "pan", "amp attack",
            "amp decay", "amp release", "amp sustain", "env depth", "env sustain", "fx dist", "fx chorus", "fx delay",
            "fx reverb", "fx phaser", "fx flanger", "fx crush", "env time"}


def src_class(s):
    n = s["name"]
    if s["kind"] == "noise":
        return "noise"
    if s["kind"] == "granular":
        return "granular"
    if s["kind"] == "wave":
        return "fm" if s["fm"] > .02 else ("basic" if n in BASIC else "wavetable")
    if SYNTH.search(n):
        return "synth-ensemble" if re.search(r"choir|string|viola|horn", n, re.I) else "analog-sample"
    for k, rx in KINDS:
        if re.search(rx, n, re.I):
            return k
    return "sample-other"


def judge(x):
    cls = [src_class(s) for s in x["srcs"]]
    tonal = [c for c in cls if c != "noise"]
    cs = set(tonal)
    issues = []
    if not tonal:
        eng = "NOISE"
    elif cs <= {"basic", "analog-sample", "wavetable", "synth-ensemble"}:
        eng = "M1"
    elif cs <= {"fm", "basic"}:
        eng = "FM6"
    elif "pluck" in cs:
        eng = "PHYS"
    elif "choir" in cs:
        eng = "VOICE"
    elif "wind" in cs:
        eng = "SAMPLE"
    elif "keys" in cs:
        eng = "SAMPLE/FM6/WHEEL"
    elif cs == {"granular"}:
        eng = "GRAIN"
    elif cs & {"strings", "brass"}:
        eng = "ANALOG"
    else:
        eng = "M1"
    score = 100
    for k, pen, why in (("wavetable", 15, "a wavetable (M1's shape scan only approximates it)"),
                        ("synth-ensemble", 10, "a sampled synth ensemble (M1 + chorus)"),
                        ("fm", 15, "FM between sources (FM6, another engine)"),
                        ("granular", 35, "granular samples (no granular source on M1/ANALOG)"),
                        ("pluck", 30, "plucked/struck instrument samples (PHYS models only)"),
                        ("choir", 30, "choir samples (VOICE formants only)"), ("wind", 30, "woodwind samples"),
                        ("brass", 30, "brass samples"), ("strings", 30, "string section samples"),
                        ("keys", 25, "keyboard samples"), ("sample-other", 35, "other samples")):
        if k in cls:
            score -= pen
            issues.append(why)
    if len(tonal) > 3:
        score -= 10
        issues.append(f"{len(tonal)} sources layered (M1: 2 oscillators + sub)")
    if len(x["filters"]) == 2:
        score -= 8
        issues.append("two filters (one on the firmware)")
    if any(f["type"] not in (0, 1, 2, 4, 5, 6, 7, 12) for f in x["filters"]):
        score -= 8
        issues.append("comb / formant / notch filter")
    m = x["mods"]
    if m["mm"]:
        score -= 10
        issues.append("multi-mod (step / rhythm shapes: no such source)")
    if m["env"] > 1:
        score -= 4 * (m["env"] - 1)
        issues.append(f"{m['env']} modulation envelopes (one filter env on the firmware)")
    if m["lfo"] > 1:
        score -= 3 * (m["lfo"] - 1)
        issues.append(f"{m['lfo']} LFOs (one, plus LFO 2 on the matrix)")
    if m["math"]:
        score -= 3
    routes = {(g, d) for g, lst in x["gest"].items() for d, w, _ in lst if abs(w) >= .05}
    gaps = sorted({f"{g} > {d}" for g, d in routes if d not in MAPPABLE})
    score -= min(15, 3 * len(gaps))
    explicit = [(g, d) for g, d in routes if d in MAPPABLE and d not in DEFAULT_COVERS[g]]
    over = max(0, len(explicit) - 9)
    if over:
        score -= 2 * over
        issues.append(f"{over} touch routings more than the firmware holds (5 routes + 4 matrix slots)")
    score = max(5, min(100, score))
    verdict = "GOOD" if score >= 70 else "PARTIAL" if score >= 45 else "POOR"
    return dict(cls=cls, eng=eng, score=score, verdict=verdict, issues=issues, gaps=gaps,
                routes=sorted(f"{g} > {d}" for g, d in routes))


# -------------------------------------------------------------- converting ---
def u7(x):
    return max(0, min(127, int(round(x * 127))))


def s6(x):
    return max(-64, min(63, int(round(x * 64))))


def wave_shape(s):
    n = s["name"]
    if s["kind"] == "wave":
        return BASIC.get(n, 20 + int(s["wtpos"] * 90))
    if re.search(r"tri", n, re.I):
        return 42
    if re.search(r"square|pwm|pulse", n, re.I):
        return 127
    return 85


ANALOG_WAVE = {0: 3, 42: 2, 85: 0, 127: 1}           # M1 SHAPE of a basic wave -> ANALOG WAVE (SIN TRI SAW SQR)
MS = dict(STRIKE=3, GLIDE=14, SLIDE=12, PRESS=11, LIFT=13)   # mod.c MS_VEL MS_GLIDE MS_SLIDE MS_PRES MS_LIFT
MD = {"pitch": 1, "cutoff": 2, "timbre": 3, "level": 4, "pan": 5, "fx dist": 6, "drive": 6, "fx chorus": 7,
      "fx delay": 8, "fx reverb": 9, "lfo rate": 10, "lfo depth": 11, "amp attack": 22, "amp decay": 22,
      "env depth": 2, "env time": 22}                # mod.c MD_* (MD_E1 = 12: E1..E8; MD_TIME 22)
MD_E1 = 12
NO_PITCH = {"pitch", "lfo rate", "lfo depth"}
GRT_DST = 2


def curve_eval(pts, x):
    for (x0, y0, c), (x1, y1, _) in zip(pts, pts[1:]):
        if x <= x1:
            t = 0.0 if x1 <= x0 else max(0.0, min(1.0, (x - x0) / (x1 - x0)))
            g = t ** (1 + 3 * c) if c >= 0 else 1 - (1 - t) ** (1 - 3 * c)
            return y0 + (y1 - y0) * g
    return pts[-1][1]


def curve_bytes(nodes, g):
    """Equator2 nodes -> (4 bytes in core.h's layout, V flag) or None (straight: GLOBAL's)"""
    if len(nodes) < 2:
        return None
    v = False
    if nodes[0][0] < -0.5:                           # (bipolar: SLIDE, GLIDE: x -1..1)
        v = curve_eval(nodes, -1.0) > 0.5            # (both ways up from the centre)
        pos = [n for n in nodes if n[0] >= 0]
        if len(pos) < 2:
            return None
        nodes = pos
    start = 0.0
    for (x0, y0, _), (x1, y1, _) in zip(nodes, nodes[1:]):
        if abs(y0) <= .02 and abs(y1) <= .02:
            start = x1
        else:
            break
    start = min(start, .94)
    out = [max(0.0, min(1.0, curve_eval(nodes, start + (1 - start) * k / 3))) for k in (1, 2, 3)]
    st, p1, p2, end = round(start * 50), round(out[0] * 50), round(out[1] * 50), round(out[2] * 50)
    if st == 0 and abs(p1 - 17) <= 1 and abs(p2 - 33) <= 1 and end == 50 and not v:
        return None
    if g == "GLIDE" and not v:
        return None                                  # (GLIDE stays straight: the pitch must follow the finger)
    return [min(47, st) + 51, p1 + 1, p2 + 1, end + 1], v


def gest_routes(x, eng):
    """-> rt[5], ra[5], matrix slots [(src, dst, amt)], notes"""
    rt, ra, slots, notes = [0] * 5, [0] * 5, [], []
    for gi, g in enumerate(GEST):
        # no pitch, vibrato or LFO from a gesture (Arbi, Dec 3: it wobbled the pitch with no way to turn it off; Equator's
        # LFO is not our LFO): GLIDE keeps its default pitch bend, the rest go to tone and level only
        lst = [(d, w) for d, w, _ in x["gest"].get(g, []) if abs(w) >= .05 and d in MAPPABLE and d not in NO_PITCH]
        if not lst:
            if g in ("SLIDE", "LIFT") and x["gest"].get(g) is None:
                rt[gi] = 1                           # GRT_OFF: Equator does nothing with it
            continue
        agg = collections.defaultdict(float)
        for d, w in lst:
            agg[d] += w
        dests = sorted(agg.items(), key=lambda kv: -abs(kv[1]))
        if all(d in DEFAULT_COVERS[g] for d, _ in dests) or g == "GLIDE":
            w = max(abs(v) for _, v in dests)
            ra[gi] = -60 if w < .1 else -35 if w < .2 else 0 if w < .5 else 25
            continue
        expl = [(d, w) for d, w in dests if d not in DEFAULT_COVERS[g] or True]
        d0, w0 = expl[0]
        dst = MD.get(d0, 0)
        if d0 == "resonance" and eng == 0:
            dst = MD_E1 + 5
        if not dst:
            continue
        if dst > MD_E1 + 7:                      # past E8 (DEPTH VEL TIME): EDIT > GESTURES can't, a matrix slot can
            slots.append((abs(w0) + 1.0, MS[g], dst, s6(w0)))
            dst = 0
        for d, w in expl[1:]:
            dd = MD_E1 + 5 if d == "resonance" and eng == 0 else MD.get(d, 0)
            if dd and dd != dst:
                slots.append((abs(w), MS[g], dd, s6(w)))
        if not dst:
            continue
        rt[gi] = GRT_DST + dst
        ra[gi] = s6(w0 * (1.0 if d0 != "pitch" else .5))
    slots = [s[1:] for s in sorted(slots, reverse=True)]
    return rt, ra, slots


def convert(x, name):
    srcs = [s for s in x["srcs"] if s["kind"] != "noise"]
    noise = sum(s["level"] for s in x["srcs"] if s["kind"] == "noise")
    srcs.sort(key=lambda s: -s["level"])
    lead = srcs[0]
    f1 = x["filters"][0] if x["filters"] else None
    ftype = None if not f1 else 0 if f1["type"] in (0, 1, 2) else 1 if f1["type"] in (4, 5) else 2 if f1["type"] in (6, 7, 12) else 0
    analog = bool(f1) and (f1["res"] >= .3 or ftype in (1, 2))
    shape = wave_shape(lead)
    second = [s for s in srcs[1:] if s["coarse"] >= lead["coarse"] - 6]
    sub = [s for s in srcs[1:] if s["coarse"] <= lead["coarse"] - 10]
    fines = [s["fine"] for s in [lead] + second]
    det = (max(fines) - min(fines)) if len(fines) > 1 else 0
    if re.search(r"detun|unison|ensemble|stack|chorus", " ".join(s["name"] for s in srcs), re.I) or lead["unison"] > 0:
        det = max(det, .12)
    mix2 = min(1.0, second[0]["level"] / max(.05, lead["level"])) if second else 0
    cut = (f1["cut"] ** .6) if f1 else 1.0
    fx = x["fx"]
    send = lambda k, v: v if k in fx else 0
    fxv = [send("dist", 20), send("chorus", 40), send("delay", 30), send("reverb", 45)]
    a, d, s_, r = x["env"]
    env = [u7(a ** .6), u7(d ** .6), u7(s_), u7(min(.8, r) ** .6)]
    fenv = s6(x["env2_cut"] * .8)
    mono = x["voice"] >= 1
    extras = []
    if analog:
        eng = 0
        e = [ANALOG_WAVE.get(shape, 0) if not sub else 6, min(127, int(det * 400)), u7(mix2 * .5), u7(min(1.0, noise)),
             max(35, u7(cut)), u7(f1["res"] * .85), u7(f1["drive"] * .7), u7(f1["ktr"]) if f1["ktr"] else 64]
        if ftype:
            extras.append(("P_FTYPE", ftype))
    else:
        eng = 14
        e = [shape, u7(mix2 * .5), max(-64, min(63, int(det * 200))), u7(sub[0]["level"] / max(.05, lead["level"]) * .8) if sub else 0,
             u7(lead["pw"] * 2) if shape == 127 and lead["kind"] == "wave" else (40 if re.search("pwm", lead["name"], re.I) else 64),
             15 if "dist" in fx else 0, u7(min(1.0, noise) * .6), max(40, u7(cut))]
    if eng == 14:   # M1's OSC 3 (core.h P_O3*): the loudest layer OSC 2 and SUB left out
        used = [lead] + second[:1] + sub[:1]
        rest = [s for s in srcs[1:] if not any(s is u for u in used) and s["level"] >= .1]
        if rest:
            o = rest[0]
            sh = wave_shape(o)
            wav = min(((85, 0), (127, 1), (42, 2), (0, 3)), key=lambda w: abs(w[0] - sh))[1]   # N_O3WAV: SAW SQR TRI SIN
            ct = (o["fine"] - lead["fine"]) * 100
            fin = max(-64, min(63, int(round((16 * abs(ct)) ** .5)) * (1 if ct >= 0 else -1)))
            if not fin and det > 0:
                fin = 10                           # a layer of a detuned stack: ~6 cents apart
            for k, v in (("P_O3LVL", u7(min(1.0, o["level"] / max(.05, lead["level"])) * .8)), ("P_O3WAV", wav),
                         ("P_O3TUN", max(-24, min(24, o["coarse"] - lead["coarse"]))), ("P_O3FIN", fin)):
                if v:
                    extras.append((k, v))
    if "phaser" in fx:
        extras += [("P_ITYPE", 6), ("P_IMIX", 64)]
    elif "flanger" in fx:
        extras += [("P_ITYPE", 7), ("P_IMIX", 64)]
    if mono:
        extras.append(("P_VOICE", 2))
        if x["porta"] > .02:
            extras.append(("P_GLIDE", u7(x["porta"] ** .8 * .5)))
    l = x["lfo1"]
    if abs(l["cut"]) > .02 or abs(l["timbre"]) > .02:   # (an LFO that only did pitch is left out: no vibrato)
        extras.append(("P_LRATE", u7(l["rate"] ** .7)))
        extras.append(("P_LWAVE", 0 if abs(l["pitch"]) > .02 else 1))
        # (no LFO > PITCH: vibrato is left to the player, LFO DEST > PIT)
        if abs(l["cut"]) > .02:
            extras.append(("P_LD_FLT", s6(l["cut"] * .6)))
        if abs(l["timbre"]) > .02:
            extras.append(("P_LD_SHP", s6(l["timbre"] * .6)))
    rt, ra, slots = gest_routes(x, eng)
    for k, (src, dst, amt) in enumerate(slots[:4]):
        extras += [(f"P_M{k + 1}SRC", src), (f"P_M{k + 1}DST", dst), (f"P_M{k + 1}AMT", amt)]
    gest = [0] * 24
    for gi, g in enumerate(GEST):
        cb = curve_bytes(x["curves"].get(g, []), g)
        if cb:
            b, v = cb
            gest[4 * gi:4 * gi + 4] = b
            gest[20] |= 1 << gi
            if v and g == "SLIDE":
                gest[20] |= 0x20
    return dict(name=name, eng=eng, e=e, env=env, fenv=fenv, mono=int(mono), fx=fxv, extras=extras, gest=gest, rt=rt,
                ra=ra, dropped_slots=max(0, len(slots) - 4))


CATS = [("B", r"bass|sub"), ("L", r"lead|solo"), ("P", r"pad|ensemble|string|choir|atmos|swell"),
        ("U", r"pluck|guitar|harp|mallet|bell|arp|sequence"), ("K", r"key|piano|organ|rhodes"), ("F", r"fx|noise|glitch")]


def cat_of(x):
    text = " ".join(x["tags"][:2] + [x["name"]]).lower()
    for c, rx in CATS:
        if re.search(rx, text):
            return c
    return "O"


def c_name(s):
    return '"' + s.replace('"', "") + '"'


def header(ports, base):
    out = ["/* SPDX-License-Identifier: GPL-3.0-only */",
           "/* GENERATED by tools/eq2_to_arbi.py from the owner's own Equator2 install: do not edit by hand.",
           " * ARBI MPE 1's Equator2-style factory sounds (docs/EQUATOR2_AUDIT.md): preset_t rows appended to M1's and",
           " * ANALOG's presets (engines.c), their categories, and each one's extra record (e2_presets.c) */",
           "#ifndef ARBI_E2_PRESETS", "#define ARBI_E2_PRESETS 1"]
    for eng, tag in ((14, "M1"), (0, "ANALOG")):
        rows = [p for p in ports if p["eng"] == eng]
        out.append(f"#define E2_{tag}_BASE {base[eng]}u   /* the engine's own presets before these */")
        out.append(f"#define E2_{tag}_N {len(rows)}u")
        out.append(f'#define E2_{tag}_CAT "{"".join(p["cat"] for p in rows)}"')
        out.append(f"#define E2_{tag}_PRESETS \\")
        for p in rows:
            out.append(f"    {{{c_name(p['name'])}, {{{', '.join(map(str, p['e']))}}}, {{{', '.join(map(str, p['env']))}}}, "
                       f"{p['fenv']}, {p['mono']}, FX({', '.join(map(str, p['fx']))})}}, \\")
        out.append("")
    out.append("#endif")
    out.append("")
    out.append("/* the extra records: e2_presets.c only (E2_WITH_EXTRA) */")
    out.append("#if defined(E2_WITH_EXTRA) && !defined(ARBI_E2_EXTRA)")
    out.append("#define ARBI_E2_EXTRA 1")
    out.append("/* packed, one record after another (e2_presets.c e2_next):")
    out.append(" *   [eng: bit 7 = M1 (14), else ANALOG (0) | preset 0..127] [n] n x [P_* id, value]")
    out.append(" *   [curve flags = mpe_gest byte 20] 4 bytes per gesture whose bit 0..4 is set (bytes 21..23: 0)")
    out.append(" *   [route mask: bit g = gesture g not DEFAULT 100 %] per set bit [mpe_rt] [mpe_ra] */")
    out.append(f"#define E2_N {len(ports)}u")
    out.append("static const uint8_t E2_PACK[] = {")
    for p in ports:
        tag = "M1" if p["eng"] == 14 else "ANALOG"
        pre = ("128u + " if p["eng"] == 14 else "") + f"E2_{tag}_BASE + {p['idx']}u"
        pv = [(k, v) for k, v in p["extras"] if not (k == "P_VOICE" and v == 2 and p["mono"])   # (mono: LEGATO already)
              and not (k in ("P_LD_PIT", "P_LD_FLT", "P_LD_SHP") and v == 0)][:24]   # e2_presets.c E2_MAXP
        b = [pre, str(len(pv))] + [f"{k}, (uint8_t){v}" for k, v in pv]
        g = p["gest"]
        b.append(str(g[20]))
        for gi in range(5):
            if g[20] >> gi & 1:
                b.append(", ".join(map(str, g[4 * gi:4 * gi + 4])))
        mask = sum(1 << gi for gi in range(5) if p["rt"][gi] or p["ra"][gi])
        b.append(str(mask))
        for gi in range(5):
            if mask >> gi & 1:
                b.append(f"{p['rt'][gi]}, (uint8_t){p['ra'][gi]}")
        out.append("    " + ", ".join(b) + f",   /* {p['name']} */")
    out.append("};")
    out.append("#endif")
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("--audit")
    ap.add_argument("--json")
    ap.add_argument("--header")
    ap.add_argument("--names")
    ap.add_argument("--min", type=int, default=70)
    ap.add_argument("--max", type=int, default=48, help="at most this many ports (best first)")
    ap.add_argument("--extra", help="JSON {sounds: [{src, name, cat}]}: themed sounds appended after the best ports, in order")
    a = ap.parse_args()
    rows = []
    for f in sorted(pathlib.Path(a.src).rglob("*.equatorpreset")):
        if f.parent.name != "MPE" or f.stem.lower().startswith("init"):
            continue
        x = parse(f)
        rows.append(dict(x, **judge(x)))
    names = json.load(open(a.names)) if a.names and pathlib.Path(a.names).exists() else {}
    good = sorted((r for r in rows if r["score"] >= a.min and r["eng"] in ("M1",)
                   and not re.search(r"percussion|drum|cymbal", " ".join(r["tags"] + [r["name"]]), re.I)), key=lambda r: -r["score"])[:a.max]
    cats = {}
    if a.extra:   # appended after the best ports, so the earlier sounds keep their numbers
        by = {r["name"]: r for r in rows}
        for s in json.load(open(a.extra))["sounds"]:
            r = by[s["src"]]
            if r not in good:
                names[r["name"]] = s["name"]
                cats[r["name"]] = s["cat"]
                good.append(r)
    base = {14: 7, 0: 12}
    count, idx = collections.Counter(), collections.Counter()
    ports = []
    for r in good:
        cat = cats.get(r["name"]) or cat_of(r)
        kind = {"B": "BASS", "L": "LEAD", "P": "PAD", "U": "PLUCK", "K": "KEYS", "F": "FX", "O": "SYNTH"}[cat]
        count[kind] += 1
        nm = names.get(r["name"]) or f"E2 {kind} {count[kind]}"
        p = convert(r, nm[:12].upper())
        p["cat"] = cat
        p["idx"] = idx[p["eng"]]
        idx[p["eng"]] += 1
        p["from"] = r["name"]
        r["port"] = dict(name=p["name"], engine="M1" if p["eng"] == 14 else "ANALOG", index=base[p["eng"]] + p["idx"])
        ports.append(p)
    if a.json:
        pathlib.Path(a.json).write_text(json.dumps(rows, indent=1))
    if a.header:
        pathlib.Path(a.header).write_text(header(ports, base))
    print(f"eq2_to_arbi: {len(rows)} MPE presets read; " +
          ", ".join(f"{k} {v}" for k, v in collections.Counter(r["verdict"] for r in rows).most_common()) +
          f"; {len(ports)} ported ({idx[14]} M1, {idx[0]} ANALOG)")
    if a.audit:
        audit(rows, ports, a.audit)


def audit(rows, ports, path):
    V = collections.Counter(r["verdict"] for r in rows)
    L = [f"# Equator2 -> ARBI MPE 1: sound audit", "",
         f"{len(rows)} Equator2 MPE presets read. GOOD {V['GOOD']}, PARTIAL {V['PARTIAL']}, POOR {V['POOR']}. "
         f"{len(ports)} ported as factory sounds.", "",
         "| Equator2 preset | designer | verdict | score | engine | ARBI sound | why not closer |", "|---|---|---|---|---|---|---|"]
    for r in sorted(rows, key=lambda r: (-r["score"], r["name"])):
        port = r.get("port")
        L.append(f"| {r['name']} | {r['designer']} | {r['verdict']} | {r['score']} | {r['eng']} | "
                 f"{port['engine'] + ' ' + str(port['index']) + ' ' + port['name'] if port else ''} | "
                 f"{'; '.join(r['issues'][:3] + r['gaps'][:2])} |")
    pathlib.Path(path).write_text("\n".join(L) + "\n")


if __name__ == "__main__":
    main()
