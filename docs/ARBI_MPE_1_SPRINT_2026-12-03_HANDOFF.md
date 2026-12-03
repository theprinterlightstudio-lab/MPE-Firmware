# ARBI MPE 1 — Sprint Handoff 2026-12-03 (HOME FILTER accepted, Phase 2.1 closed)

**Repo (canonical, only):** `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator`
**Branch:** `m1-oscillator` | **HEAD:** `0a0df82` + uncommitted work (not committed yet)
**Supersedes:** `ARBI_MPE_1_HOME_FILTER_VALIDATION_BLOCKER_HANDOFF.md` (its blocker is resolved).

## 1) Status

- **HOME FILTER: ACCEPTED.** Structural audit PASS, `home_filter_test` PASS, fresh AC79 build PASS, full regression PASS, target budget PASS.
- **Phase 2.1: CLOSED.** BT/G2 build measurements waived (Bluetooth is handled by FM Buddy; see `docs/M1_DECISION_RECORD.md`).

## 2) What changed this sprint

- **Git metadata is self-contained.** `.git` is now a real folder inside the repo (was a worktree link to another location). All branches (`m1-oscillator`, `arbi-mpe-1.1`, `mpe-expression`) and history copied; no remote. Status before/after identical; works from Windows, WSL and Linux. Safety copy of the tree (without `build\`) + `_uncommitted.patch`: `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator-safety-20261203`.
- **`tests/sound15_test.c`:** the EDIT > FILTER page lookup now also requires `fam == FAM_EDIT`. HOME FILTER added a second page titled "FILTER" (`FAM_TRK`), and the old lookup took the last match. Test-only fix, no firmware change.
- **`tools/build.py`:** every build also writes `build/ARBI-MPE-1.fwsc` (`ARBI-MPE-1-BT.fwsc` for `FELUCCA_BT=1`), byte-identical to `felucca.fwsc` (kept: the loader/OTA tests read it by name).
- **`tools/arbi/`:** `build-and-test.sh` (build + full `tests/run_tests.sh`, stops if SDK/toolchain missing), `build-and-test.ps1`, `finish-tests.sh` (targeted re-run with per-step time limits), `fix-git.ps1` (one-time, already run; do not run again).
- **`docs/M1_DECISION_RECORD.md`:** BT/G2 waiver + repository authority note.

## 3) Evidence

| Gate | Result | Evidence |
|---|---|---|
| AC79 build | PASS | `build/hf_build.log`, BUILD_EXIT=0. `felucca.bin` sha256 `1e6554f60b790b03a94bc27108fba716c113ecb2cb918683d004f406d7fd6d3e`; `felucca.fwsc` = `ARBI-MPE-1.fwsc` sha256 `bc6197fb065db61c1344f51a456b4f093625c841d070f2f681e12369bf018dad` (610304 B) |
| Full host suite (up to ASan backup_test) | PASS except 1 | `build/hf_tests.log`: only failure `sound15: EDIT > FILTER ... after EDIT 2` (test lookup, fixed). All 4 SLICE/M1 configs 0 failures; UI lint; persistence; editor; golden. The run then stalled ~45 min while compiling ASan `robust_test` (environmental; did not recur). |
| Re-run of the fixed test + the rest of the suite | ALL PASS | `build/hf_finish.log`: sound15, home_filter, ASan robust/fun10/fm6bank, fuzz_ed/proj/smp, target budget, installer CLI, DX7 MPE bank tool. |
| Web tests (`web/test_web.mjs`, `web/test_backup.mjs`) | SKIPPED | no `node` in WSL. `web/editor.html` and `web/test_web.mjs` are modified, so run these once node is installed. |
| Browser emulator | SKIPPED | no `emcc` on PATH in the test shell. |

## 4) How to build and test

```
wsl -d Ubuntu-22.04 --cd "G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator" -- bash tools/arbi/build-and-test.sh
```
(Calling `wsl ... bash script.sh` avoids PowerShell 5.1 breaking paths with spaces.)

## 5) Next

1. Flash `build/ARBI-MPE-1.fwsc` and check the HOME FILTER page on the FM-1 (CUT/RES/FLT/DRV per engine, UNAVAIL on M1). Recovery: stock V15 package as before.
2. Commit the accepted state on `m1-oscillator` (Arbi's call).
3. Install node in WSL and run the two web tests.
4. Phase 3: M1 oscillator DSP (engine ID 14).
