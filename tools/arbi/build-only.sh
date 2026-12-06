#!/bin/bash
# ARBI MPE 1 - fresh AC79 firmware build only (no host tests), then the web suite's site/ picks up the new .fwsc.
# From PowerShell:  wsl -d Ubuntu-22.04 --cd "G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator" -- bash tools/arbi/build-only.sh
cd "$(dirname "$0")/../.." || exit 1
REPO="$(pwd)"
export JIELI_TOOLCHAIN=/mnt/c/Users/arbib/.jieli/jieli-linux-toolchains-20260730.1
export AC79_SDK="$(cd "$REPO/../../AC79_SDK/fw-AC79_AIoT_SDK" && pwd)"
[ -f "$AC79_SDK/cpu/wl82/tools/uboot.boot" ] || { echo "SDK NOT FOUND - stop"; exit 1; }
[ -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ] || { echo "TOOLCHAIN NOT FOUND - stop"; exit 1; }
./build.sh > build/hf_build.log 2>&1
B=$?
echo "BUILD_EXIT=$B" | tee -a build/hf_build.log
[ $B -eq 0 ] || { tail -20 build/hf_build.log; exit 1; }
tail -6 build/hf_build.log
ls -l build/ARBI-MPE-1.fwsc build/felucca.fwsc
python3 web/make_suite.py build/ARBI-MPE-1.fwsc site | tail -1
