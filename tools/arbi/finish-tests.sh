#!/bin/bash
# ARBI MPE 1 - re-run the HOME FILTER-related tests and the part of run_tests.sh that hung, each with a time limit.
# Run from WSL: wsl -d Ubuntu-22.04 --cd "<repo>" -- bash tools/arbi/finish-tests.sh
cd "$(dirname "$0")/../.." || exit 1
OUT=build/host; A=$OUT/asan; mkdir -p "$A" build/sound15_demo
LOG=build/hf_finish.log; : > "$LOG"
CC="cc -O1 -Wall -Wno-unused-function"
SAN="-O1 -g -fsanitize=address,undefined -fno-sanitize=signed-integer-overflow,shift,bounds,object-size,pointer-overflow -fno-sanitize-recover=undefined -w"
SCC="cc $SAN -Ibuild/gen -Ifirmware/src"
export ASAN_OPTIONS=detect_leaks=0
fail=0
run() { # name, limit-seconds, command...
    local n=$1 lim=$2; shift 2
    local t0=$(date +%s)
    timeout "$lim" "$@" >> "$LOG" 2>&1; local r=$?
    local s="PASS"; [ $r -eq 124 ] && s="TIMEOUT(${lim}s)"; [ $r -ne 0 ] && [ $r -ne 124 ] && s="FAIL($r)"
    [ "$s" = PASS ] || fail=1
    printf '%-44s %-14s %ss\n' "$n" "$s" "$(( $(date +%s) - t0 ))" | tee -a "$LOG"
}
build() { timeout 900 "$@" >> "$LOG" 2>&1 || { echo "compile failed/timeout: $*" | tee -a "$LOG"; fail=1; return 1; }; }

build $CC -O2 -w -Ibuild/gen -Ifirmware/src -o $OUT/sound15_test tests/sound15_test.c -lm && run sound15_test 600 $OUT/sound15_test build/sound15_demo
build $CC -w -Ibuild/gen -Ifirmware/src -o $OUT/home_filter_test tests/home_filter_test.c -lm && run home_filter_test 300 $OUT/home_filter_test
for t in robust_test fun10_test fm6bank_test; do
    build $SCC -o $A/$t tests/$t.c -lm && run "ASan $t" 900 $A/$t
done
build $SCC -o $A/fuzz_ed tests/fuzz_ed.c -lm && run "ASan fuzz_ed" 900 $A/fuzz_ed 20000 7
build $SCC -o $A/fuzz_proj tests/fuzz_proj.c -lm && run "ASan fuzz_proj" 900 $A/fuzz_proj 5000 13
build $SCC -o $A/fuzz_smp tests/fuzz_smp.c -lm && run "ASan fuzz_smp" 900 $A/fuzz_smp 1000 17
run "target budget" 300 python3 tests/target_budget.py build/felucca.dis tests/target_budget.txt
run "installer CLI" 300 python3 tests/install_test.py
if command -v node >/dev/null; then
    run "web editor tests" 300 node web/test_web.mjs
    run "web backup tests" 300 node web/test_backup.mjs
else echo "web tests skipped (no node)" | tee -a "$LOG"; fi
run "DX7 MPE bank tool" 300 python3 tools/test_dx7_mpe_bank.py
[ $fail -eq 0 ] && echo "FINISH: ALL PASSED" | tee -a "$LOG" || echo "FINISH: SOMETHING FAILED (see build/hf_finish.log)" | tee -a "$LOG"
