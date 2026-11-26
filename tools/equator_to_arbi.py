#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ARBI MPE 1: ROLI Equator presets (your own installed copy) -> a library file for the web editor (felucca-library).

  tools/equator_to_arbi.py PRESET_DIR OUT.json [--desc build/host/desc.json] [--report OUT.md] [--all]

Reads every *.equatorpreset under PRESET_DIR (XML; some carry binary blobs, so it is read by pattern) and makes one ANALOG
sound for each that is built from oscillators (with --all: the sample-based ones too, their oscillator part only):

  oscillators -> WAVE (the loudest one's shape), DTN (their fine tuning's spread), MIX (the second one's level), NOIS
  filter 1    -> CUT RES, TYPE (LP / BP / HP), KTR; envelope 2 on the cutoff -> the filter envelope's depth
  amp env     -> ATK DEC SUS REL; LFO 1 -> RATE WAVE and its depth on the pitch / cutoff
  FX          -> REV (wet), DLY, CHO, DST; voice -> MONO when it is
  curves      -> the sound's own STRIKE GLIDE PRESS LIFT curves (Equator's STRIKE0 BEND0 PRESS0 LIFT0), as "gest"
  gestures    -> the 4 modulation slots: the strongest of Press / Slide / Lift / Strike on cutoff, level, pitch
                 (PRES, SLIDE, LIFT, VEL -> CUT, AMP, VIB, PITCH), as Equator's mod matrix has them

Nothing of ROLI's is copied into the file but numbers: each sound is named by its kind and a number (PAD 1, LEAD 2, ..);
the preset it came from is in its tags, for you. An approximation: ANALOG is two oscillators and one filter where Equator
has three oscillators, samples, two filters and five envelopes; the report says how much of each preset was carried.
Load the file in the web editor (LIBRARY > IMPORT), listen, and send the ones you keep to user slots yourself.
"""
import argparse, json, re, pathlib, collections, datetime

P = re.compile(r'<PARAM\s+id="([^"]*)"\s+value="([^"]*)"')
C = re.compile(r'<CONNECTION\s+source="([^"]*)"\s+dest="([^"]*)"\s+weight="([^"]*)"')
KINDS = [("PAD", r"pad|ensemble|choir|atmos|swell|strings?"), ("LEAD", r"lead|solo"), ("BASS", r"bass|sub"),
         ("KEYS", r"key|piano|organ|rhodes|ep\b|clav"), ("PLUCK", r"pluck|harp|guitar|dulcimer|kalimba|mallet"),
         ("BELL", r"bell|glock|chime|vibra"), ("BRASS", r"brass|horn|trumpet"), ("FX", r"fx|noise|drone|wind")]
ANALOG_WAVE = {0: 3, 1: 2, 2: 0, 3: 1, 4: 4}        # Equator shape -> ANALOG WAVE (SIN TRI SAW SQR PWM -> 3 2 0 1 4)


def f(params, k, d=0.0):
    try:
        return float(params.get(k, d))
    except ValueError:
        return d


def u7(x):
    return max(0, min(127, int(round(x * 127))))


def s7(x):
    return max(-64, min(63, int(round(x * 64))))


def kind_of(name):
    n = name.lower()
    for k, rx in KINDS:
        if re.search(rx, n):
            return k
    return "SYNTH"


def convert(path, keys, pe0):
    s = path.read_text(errors="replace")
    p = dict(P.findall(s))
    conns = [(a, b, float(w)) for a, b, w in C.findall(s) if not a.startswith("No Mod") and float(w) != 0.0]
    oscs = [i for i in (1, 2, 3) if f(p, f"OSC {i}Enabled") >= 0.5 and f(p, f"OSC {i}Level", 1) > 0.05]
    sampler = f(p, "Sampler 1Enabled") >= 0.5 or f(p, "Sampler 2Enabled") >= 0.5
    if not oscs:
        return None, {"name": path.stem, "skipped": "samples only"}
    v = {k: None for k in keys}
    carried, total = 0, 0

    def put(key, val):
        nonlocal carried
        if key in v:
            v[key] = val
            carried += 1

    # oscillators
    lead = max(oscs, key=lambda i: f(p, f"OSC {i}Level", 1))
    put("E0", ANALOG_WAVE.get(int(f(p, f"OSC {lead}Waveform")), 0))
    fines = [f(p, f"OSC {i}Fine") for i in oscs]
    put("E1", u7(min(1.0, (max(fines) - min(fines)) * 1.2)) if len(oscs) > 1 else 0)
    second = [i for i in oscs if i != lead]
    put("E2", u7(f(p, f"OSC {second[0]}Level", 1) * 0.5) if second else 0)
    put("E3", u7(f(p, "NoiseLevel") * 0.5) if f(p, "NoiseEnabled") >= 0.5 else 0)
    total += 4
    # filter 1
    cut, res = f(p, "Filter 1CutOff", 1.0), f(p, "Filter 1Resonance")
    env_cut = sum(w for a, b, w in conns if a.startswith("Envelope 2") and "Cutoff" in b)
    put("E4", u7(min(1.0, cut ** 0.6)))
    put("E5", u7(res * 0.8))
    ftype = int(f(p, "Filter 1Type"))
    put("TYPE", 2 if ftype in (2, 3) else 1 if ftype in (4, 5) else 0)
    put("E7", 64)
    total += 4
    if env_cut:
        put("FLT", s7(env_cut * 0.8))                  # the envelope's cutoff depth (ENV page)
    # amp envelope
    for key, ek in (("ATK", "Attack"), ("DEC", "Decay"), ("SUS", "Sustain"), ("REL", "Release")):
        put(key, u7(f(p, "Amp Envelope" + ek, 0.0 if ek == "Attack" else 0.5)))
    total += 4
    # LFO 1
    if f(p, "LFO 1Level") > 0.01:
        put("RATE", u7(f(p, "LFO 1Frequency") ** 0.7))
        put("WAVE", {0: 0, 1: 1, 2: 2, 3: 3}.get(int(f(p, "LFO 1WaveShape")), 0))
        lp = sum(w for a, b, w in conns if a.startswith("LFO 1") and ("Coarse" in b or "Fine" in b))
        lc = sum(w for a, b, w in conns if a.startswith("LFO 1") and "Cutoff" in b)
        if lp:
            put("PIT#2", s7(lp * 0.25))             # (the LFO page's)
        if lc:
            put("FLT#2", s7(lc * 0.6))
        total += 2
    # FX
    put("REV", u7(f(p, "Reverb Wet") * 1.3) if f(p, "ReverbEnabled") >= 0.5 else 0)
    put("DLY", 40 if f(p, "DelayEnabled") >= 0.5 else 0)
    put("CHO", u7(f(p, "Chorus Amount")) if f(p, "ChorusEnabled") >= 0.5 else 0)
    put("DST", u7((f(p, "Distortion Drive") - 0.3) * 1.2) if f(p, "DistortionEnabled") >= 0.5 else 0)
    total += 4
    # gestures -> the 4 matrix slots: PRES SLIDE LIFT VEL on CUT AMP VIB PITCH, the strongest first
    SRC = {"Press": 11, "Slide": 12, "Lift": 13, "Strike": 3}
    DST = [("Cutoff", 2), ("Amp Envelope", 4), ("LFO", 11), ("Pulse Width", 3)]
    sums = collections.Counter()
    for a, b, w in conns:
        g = a.split(" ")[0]
        if g not in SRC:
            continue
        for frag, d in DST:
            if frag in b:
                if not (g == "Strike" and d == 4):     # (the velocity plays the level anyway)
                    sums[(SRC[g], d)] += w
                break
    slots = sorted(sums.items(), key=lambda kv: -abs(kv[1]))[:4]
    for k, ((src, dst), w) in enumerate(slots):
        put(f"SRC{k + 1}", src)
        put(f"DST{k + 1}", dst)
        put(f"AMT{k + 1}", max(-64, min(63, int(round(w * 40)))))
    total += max(1, len(sums))
    carried_g = len(slots)
    # voice
    if f(p, "VoiceMode", 0) >= 1 or re.search(r"\bmono\b|lead", path.stem, re.I):
        put("VCE", 1)
    # closeness: what Equator uses here that ANALOG has no room for
    g_targets = {(a.split(" ")[0], b) for a, b, w in conns if a.split(" ")[0] in SRC}
    envs = {a.split(":")[0] for a, b, w in conns if re.match(r"Envelope [345]", a)}
    score = 100 - (12 if len(oscs) > 2 else 0) - (30 if sampler else 0) - (10 if f(p, "Filter 2Enabled") >= 0.5 else 0)
    score -= 5 * len(envs) + min(25, 2 * max(0, len(g_targets) - carried_g))
    score = max(5, score)
    gest, ncurves = curves(s)
    return v, {"name": path.stem, "samples": sampler, "oscs": len(oscs), "gestures": carried_g, "score": score,
               "gest": gest, "curves": ncurves}


# Equator's response curves (STRIKE0 PRESS0 LIFT0 BEND0: points X Y, each segment bent by its Coefficient) -> the sound's
# own 4-point curves (core.h: START, the output at a third, two thirds and the whole of the travel after it), 24 bytes:
# [4g + k] the value + bias (START + 51, the others + 1), [20] bit g: gesture g has its own curve. A straight curve stays
# GLOBAL. Gestures: STRIKE 0, GLIDE 1, SLIDE 2, PRESS 3, LIFT 4
CURVE_TAGS = {"STRIKE0": 0, "BEND0": 1, "PRESS0": 3, "LIFT0": 4}


def curve_eval(pts, x):
    for (x0, y0, c), (x1, y1, _) in zip(pts, pts[1:]):
        if x <= x1 or (x1, y1) == pts[-1][:2]:
            t = 0.0 if x1 <= x0 else max(0.0, min(1.0, (x - x0) / (x1 - x0)))
            g = t ** (1 + 3 * c) if c >= 0 else 1 - (1 - t) ** (1 - 3 * c)
            return y0 + (y1 - y0) * g
    return pts[-1][1]


def curves(s):
    b, n = [0] * 24, 0
    for tag, g in CURVE_TAGS.items():
        m = re.search(rf"<{tag}>(.*?)</{tag}>", s, re.S)
        if not m:
            continue
        pts = []
        for pm in re.finditer(r'<Point\s+X="([^"]+)"\s+Y="([^"]+)"(?:\s+Coefficient="([^"]+)")?', m.group(1)):
            pts.append((float(pm.group(1)), float(pm.group(2)), float(pm.group(3) or 0)))
        if len(pts) < 2:
            continue
        start = 0.0
        for (x0, y0, _), (x1, y1, _) in zip(pts, pts[1:]):
            if y0 <= 0.001 and y1 <= 0.001:
                start = x1                                   # (still at the bottom: the dead zone goes on)
            else:
                break
        start = min(start, 0.94)
        out = [curve_eval(pts, start + (1 - start) * k / 3) for k in (1, 2, 3)]
        st, p1, p2, end = round(start * 50), round(out[0] * 50), round(out[1] * 50), round(out[2] * 50)
        if st == 0 and abs(p1 - 17) <= 1 and abs(p2 - 33) <= 1 and end == 50:
            continue                                         # (straight: GLOBAL)
        b[4 * g:4 * g + 4] = [max(0, min(47, st)) + 51, max(0, min(50, p1)) + 1, max(0, min(50, p2)) + 1,
                              max(0, min(50, end)) + 1]
        b[20] |= 1 << g
        n += 1
    return (b if n else None), n


def keys_from(desc):
    d = json.load(open(desc))
    pe0, pc = d["P_E0"], d["P_COUNT"]
    seen, out = {}, []
    for i in range(pc):
        if i >= pe0:
            out.append(f"E{i - pe0}")
            continue
        l = d["TP"][i].get("label") or f"P{i}"
        seen[l] = seen.get(l, 0) + 1
        out.append(f"{l}#{seen[l]}" if seen[l] > 1 else l)
    return out, pe0, [e.get("name") for e in d["ENG"]]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("out")
    ap.add_argument("--desc", default="build/host/desc.json")
    ap.add_argument("--report")
    ap.add_argument("--all", action="store_true", help="the sample-based presets too (their oscillators only)")
    ap.add_argument("--names", action="store_true", help="name each sound after its Equator preset (personal use)")
    a = ap.parse_args()
    keys, pe0, engines = keys_from(a.desc)
    now = datetime.datetime.now(datetime.timezone.utc).isoformat()
    patches, rows, count = [], [], collections.Counter()
    for path in sorted(pathlib.Path(a.src).rglob("*.equatorpreset")):
        v, info = convert(path, keys, pe0)
        if path.stem.lower().startswith("init"):
            continue                                    # (Equator's blank templates)
        if v is None or (info["samples"] and not a.all):
            rows.append(info | {"skipped": info.get("skipped", "uses samples (--all: its oscillators only)")})
            continue
        kind = kind_of(path.stem)
        count[kind] += 1
        name = f"{kind} {count[kind]}"
        if a.names:                                     # (your own library, for your own use: its preset's name)
            base = re.sub(r"[^A-Z0-9 +&-]", "", path.stem.upper()).strip()[:16].strip() or name
            count["#" + base] += 1
            name = base if count["#" + base] == 1 else f"{base[:14]} {count['#' + base]}"
        info["as"] = name
        rows.append(info)
        pt = {"name": name, "engine": 0, "engineName": engines[0], "params": [v[k] for k in keys],
              "pattern": None, "tags": ["equator", path.stem], "created": now, "modified": now}
        if info.get("gest"):
            pt["gest"] = info["gest"]                   # (its own curves: the editor sends them with it, ARBI MPE 1)
        patches.append(pt)
    lib = {"format": "felucca-library", "version": 1, "kind": "library", "firmware": "ARBI MPE 1",
           "pCount": len(keys), "pE0": pe0, "paramLabels": keys, "engines": engines, "exported": now, "patches": patches}
    pathlib.Path(a.out).write_text(json.dumps(lib, indent=1))
    if a.report:
        lines = ["# Equator -> ARBI MPE 1", "", f"{len(patches)} sounds made, {len(rows) - len(patches)} skipped.", "",
                 "| ARBI sound | from (your Equator preset) | oscillators | gestures carried | own curves | closeness |",
                 "|---|---|---|---|---|---|"]
        for r in sorted((r for r in rows if "as" in r), key=lambda r: -r["score"]):
            lines.append(f"| {r['as']} | {r['name']} | {r['oscs']} | {r['gestures']} | {r['curves']} | {r['score']} % |")
        lines += ["", "Skipped:", ""] + [f"- {r['name']}: {r['skipped']}" for r in rows if "skipped" in r]
        pathlib.Path(a.report).write_text("\n".join(lines) + "\n")
    print(f"equator_to_arbi: {len(patches)} sounds -> {a.out}; skipped {len(rows) - len(patches)}")


if __name__ == "__main__":
    main()
