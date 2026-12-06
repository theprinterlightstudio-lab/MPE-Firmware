#!/usr/bin/env python3
"""ARBI MPE 1: put the Stream Deck bridge (sdbridge.js, beside this file) into an emulator page, inline.
   python3 add-streamdeck.py PAGE.html [PAGE2.html ...]
Safe to run again: the block between the ARBI-SD-BRIDGE marks is replaced. It goes before the page's first <script>,
so it is there before the page makes its AudioWorkletNode. --remove takes it out."""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
BEGIN, END = "<!-- ARBI-SD-BRIDGE -->", "<!-- /ARBI-SD-BRIDGE -->"

def main(args):
    remove = "--remove" in args
    pages = [a for a in args if a != "--remove"]
    if not pages:
        print(__doc__); return 2
    js = open(os.path.join(HERE, "sdbridge.js"), encoding="utf-8").read()
    block = BEGIN + "\n<script>\n" + js + "</script>\n" + END + "\n"
    for p in pages:
        s = open(p, encoding="utf-8", newline="").read()
        s = re.sub(re.escape(BEGIN) + r".*?" + re.escape(END) + r"\n?", "", s, flags=re.S)
        if not remove:
            i = s.find("<script")
            if i < 0:
                i = s.find("</body>")
            if i < 0:
                print(p + ": no <script> or </body>, skipped"); continue
            s = s[:i] + block + s[i:]
        with open(p, "w", encoding="utf-8", newline="") as f:
            f.write(s)
        print(p + (": bridge removed" if remove else ": bridge added"))
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
