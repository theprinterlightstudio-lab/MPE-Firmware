#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# ARBI MPE 1 local tester: builds the web suite (site/) from this folder and serves it at http://localhost:8791/
#   Home, Install, Editor, Sound Designer, Sequencer and the Virtual FM-1, all on one local site.
# Windows: double-click ARBI-TESTER.bat (it runs this in WSL). WSL / Linux: sh arbi-tester.sh [port]
# The Virtual FM-1 is rebuilt when Emscripten is found (~/emsdk); without it the copy already in site/virtual/ is used.
# The firmware package is build/ARBI-MPE-1.fwsc (./build.sh); without it the one already in site/firmware/ is used.
set -e
cd "$(dirname "$0")"
PORT="${1:-8791}"
if [ -f "$HOME/emsdk/emsdk_env.sh" ] && ! command -v emcc >/dev/null 2>&1; then
    . "$HOME/emsdk/emsdk_env.sh" >/dev/null 2>&1 || true
fi
if command -v emcc >/dev/null 2>&1 && [ -f build/gen/felucca_tables.h ]; then
    echo "tester: building the Virtual FM-1 (web/emu/build.sh)"
    sh web/emu/build.sh || echo "tester: the Virtual FM-1 build failed; using the copy in site/virtual/"
else
    echo "tester: no Emscripten or no build/gen: using the Virtual FM-1 already in site/virtual/"
fi
if [ -f build/ARBI-MPE-1.fwsc ]; then
    python3 web/make_suite.py build/ARBI-MPE-1.fwsc site || echo "tester: make_suite.py failed: serving site/ as it is"
else
    echo "tester: no build/ARBI-MPE-1.fwsc: serving site/ as it is"
fi
echo
echo "  ARBI MPE 1 local tester:  http://localhost:$PORT/"
echo "  Virtual FM-1:             http://localhost:$PORT/virtual/"
echo "  Close FM Buddy before you connect a real FM-1. Ctrl+C stops the tester."
echo
exec python3 -m http.server "$PORT" --directory site
