#!/bin/bash
# ARBI MPE 1 - fresh AC79 build + full host tests (includes target budget). Run from WSL via build-and-test.ps1.
cd "$(dirname "$0")/../.." || exit 1
REPO="$(pwd)"
export JIELI_TOOLCHAIN=/mnt/c/Users/arbib/.jieli/jieli-linux-toolchains-20260730.1
export AC79_SDK="$(cd "$REPO/../../AC79_SDK/fw-AC79_AIoT_SDK" && pwd)"
echo "REPO=$REPO"
echo "SDK=$AC79_SDK"
echo "HEAD=$(git -c safe.directory='*' rev-parse --short HEAD)"
[ -f "$AC79_SDK/cpu/wl82/tools/uboot.boot" ] || { echo "SDK NOT FOUND - stop"; exit 1; }
[ -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ] || { echo "TOOLCHAIN NOT FOUND - stop"; exit 1; }

./build.sh > build/hf_build.log 2>&1
B=$?
echo "BUILD_EXIT=$B" | tee -a build/hf_build.log
[ $B -eq 0 ] || { tail -20 build/hf_build.log; exit 1; }
sha256sum build/felucca.bin build/felucca.fwsc | tee -a build/hf_build.log

tests/run_tests.sh > build/hf_tests.log 2>&1
T=$?
echo "TESTS_EXIT=$T" | tee -a build/hf_tests.log
tail -8 build/hf_tests.log
