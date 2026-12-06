#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ARBI MPE 1: make the web suite (the folder GitHub Pages serves, and the one the local tester serves).

  python3 web/make_suite.py [build/ARBI-MPE-1.fwsc] [OUT_DIR=site]

  OUT/index.html               home (web/index.html)
  OUT/install.html             the web installer (web/index_pkg.html, fm1pkg.js + fm1ota.js + fm1backup.js inlined)
  OUT/editor.html              the web editor (web/editor.html, + fukiai.ttf, FUKIAI-LICENSE.txt, fm1backup.js)
  OUT/sound.html, seq.html     the sound designer and the sequencer
  OUT/suite.js, arbi-mpe-1.jpg the top bar / VIRTUAL FM-1 switch, the logo
  OUT/virtual/                 the Virtual FM-1 (build/emu: web/emu/build.sh), if it has been built
  OUT/firmware/ARBI-MPE-1-V1.0.fwsc  the package (+ LICENSE, LICENSING.md, LICENSES/)

The package must be a Felucca-loader package (tools/fm1pkg_make.py, as build.sh makes it): no vendor files.
"""
import json
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
from make_site import product_of, strip_module  # noqa: E402  (the same checks and inlining as Felucca's site)

PAGES = ("index.html", "editor.html", "sound.html", "seq.html")
FILES = ("suite.js", "arbi-mpe-1.jpg", "fukiai.ttf", "FUKIAI-LICENSE.txt", "fm1backup.js")
EMU = ("index.html", "worklet.js", "arbi-mpe-1.jpg", "felucca.wasm", "fonts/DotGothic16-subset.woff", "fonts/OFL.txt")


def mpe_version():
    m = re.search(r'#define MPE_VERSION "([^"]+)"', (ROOT / "firmware/src/core.h").read_text(encoding="utf-8"))
    return m.group(1) if m else "V1.0"


def main(pkg=None, out=None):
    pkg = Path(pkg) if pkg else ROOT / "build" / "ARBI-MPE-1.fwsc"
    out = Path(out) if out else ROOT / "site"
    raw = pkg.read_bytes()
    product = product_of(raw)
    if not re.fullmatch(r"FM-1_9\d\d", product):
        raise SystemExit(f"{pkg}: identity {product!r} is not a Felucca package (FM-1_9xx)")
    if b"FELUCCA-LOADER-1" not in raw:
        raise SystemExit(f"{pkg}: no Felucca loader in it (a package patched from an official one carries vendor files)")
    version = mpe_version()
    name = f"ARBI-MPE-1-{version}.fwsc"

    out.mkdir(parents=True, exist_ok=True)
    fw = out / "firmware"
    fw.mkdir(exist_ok=True)
    for old in fw.glob("*.fwsc"):                       # one package: the current one
        if old.name != name:
            old.unlink()
    shutil.copy(pkg, fw / name)
    (fw / "LICENSES").mkdir(exist_ok=True)
    names = sorted(f.name for f in (ROOT / "LICENSES").glob("*.txt"))
    for n in names:
        shutil.copy(ROOT / "LICENSES" / n, fw / "LICENSES" / n)
    (fw / "LICENSES" / "index.html").write_text(
        '<!doctype html><meta charset="utf-8"><title>ARBI MPE 1 licences</title><h1>Licence texts</h1><ul>'
        + "".join(f'<li><a href="{n}">{n}</a></li>' for n in names)
        + '</ul><p><a href="../LICENSING.md">LICENSING.md</a> · <a href="../LICENSE">LICENSE (GPL-3.0)</a></p>\n',
        encoding="utf-8")
    for doc in ("LICENSE", "LICENSING.md"):
        shutil.copy(ROOT / doc, fw / doc)

    html = (HERE / "index_pkg.html").read_text(encoding="utf-8")
    lib = "\n".join(strip_module((HERE / f).read_text(encoding="utf-8")) for f in ("fm1pkg.js", "fm1ota.js", "fm1backup.js"))
    meta = json.dumps({"version": version, "product": product, "pkg": "firmware/" + name})
    for mark in ("/*LIB*/", "/*META*/"):
        if html.count(mark) != 1:
            raise SystemExit(f"index_pkg.html must contain {mark} once")
    (out / "install.html").write_text(html.replace("/*LIB*/", lib).replace("/*META*/", meta), encoding="utf-8")

    for f in PAGES + FILES:
        if (HERE / f).exists():
            shutil.copy(HERE / f, out / f)
    home = out / "index.html"                            # the home page's download link: this package's name
    home.write_text(home.read_text(encoding="utf-8").replace("@FWSC@", name), encoding="utf-8")
    (out / ".nojekyll").write_text("")                   # GitHub Pages: serve the files as they are

    emu = ROOT / "build" / "emu"
    if (emu / "felucca.wasm").exists():
        for f in EMU:
            (out / "virtual" / f).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(emu / f, out / "virtual" / f)
        vmsg = f"virtual/ ({(emu / 'felucca.wasm').stat().st_size} B wasm)"
    elif (out / "virtual" / "felucca.wasm").exists():
        vmsg = "virtual/ kept (no build/emu: run web/emu/build.sh to refresh it)"
    else:
        vmsg = "NO virtual/ (run web/emu/build.sh first)"
    print(f"suite: {out}: install.html, editor, sound, seq, firmware/{name} ({len(raw)} B, {product}), {vmsg}")


if __name__ == "__main__":
    a = sys.argv[1:]
    if a and a[0] in ("-h", "--help"):
        sys.exit(__doc__)
    main(*(a[:2]))
