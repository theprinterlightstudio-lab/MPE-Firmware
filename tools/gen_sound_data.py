#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ARBI MPE 1: refresh the data web/sound.html carries (the value tables for its displays and its simulated device's
parameter / engine / preset tables) from the firmware's own: build/gen/felucca_tables.h and tests/descdump.c's JSON.

    cc -O1 -w -Ibuild/gen -Ifirmware/src -o build/host/descdump tests/descdump.c -lm
    build/host/descdump > build/host/desc.json
    python3 tools/gen_sound_data.py build/host/desc.json

Run it after a change to the engines, presets or parameter tables (the page reads everything else from the FM-1)."""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TABLES = ("TIME_MS_X10", "LFO_HZ_X100", "CUTOFF_HZ", "LEVEL_DB_X10")


def main() -> int:
    desc = json.loads(Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build/host/desc.json").read_text())
    h = (ROOT / "build/gen/felucca_tables.h").read_text()
    out = {}
    for name in TABLES:
        m = re.search(name + r"\[\d*\]\s*=\s*\{([^}]*)\}", h)
        if not m:
            sys.exit(f"{name} not found in build/gen/felucca_tables.h")
        out[name] = [int(x, 0) for x in re.findall(r"-?(?:0x[0-9a-fA-F]+|\d+)", m.group(1))]
        assert len(out[name]) == 128, name
    keep = ("name", "e", "env", "fenv", "mono", "fx")
    out["MOCK"] = {
        "P_COUNT": desc["P_COUNT"], "G_COUNT": desc["G_COUNT"], "P_E0": desc["P_E0"], "NSTEP": desc["NSTEP"],
        "TP": desc["TP"], "ORDER": desc["ORDER"], "TRK_DEF": desc["TRK_DEF"],
        "ENG": [{"name": e["name"], "titles": e.get("titles"), "edit": e["edit"],
                 "presets": [{k: p[k] for k in p if k in keep} for p in e.get("presets", [])]} for e in desc["ENG"]],
    }
    data = json.dumps(out, separators=(",", ":"))
    assert "</" not in data
    page = ROOT / "web/sound.html"
    s = page.read_text(encoding="utf-8")
    a = '<script id="data" type="application/json">'
    i = s.index(a) + len(a)
    j = s.index("</script>", i)
    page.write_text(s[:i] + data + s[j:], encoding="utf-8", newline="")
    print(f"web/sound.html: {len(data)} bytes of data")
    return 0


if __name__ == "__main__":
    sys.exit(main())
