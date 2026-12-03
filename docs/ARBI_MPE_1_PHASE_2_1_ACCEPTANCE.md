# ARBI MPE 1 — Phase 2.1 Final Acceptance

## Canonical Repository

- **Path**: `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator`
- **Branch**: `m1-oscillator`
- **HEAD**: `0a0df82` (`STYLE BANNER...`)
- **Worktree**: dirty/uncommitted; intentional Phase 2.1 changes preserved. No reset/clean/stash/commit/merge performed.

### Inventory (recorded before validation)

`git status --short --branch`:
- Modified: `firmware/src/category.c`, `firmware/src/core.h`, `firmware/src/engines.c`, `firmware/src/favorites.c`, `firmware/src/midi_control.c`, `firmware/src/midi_learn.c`, `firmware/src/project.c`, `firmware/src/settings_persist.c`, `firmware/src/ui_layer.c`, `firmware/src/upreset.c`, `tests/regress.c`, `tests/run_tests.sh`, `tests/ui155_test.c`, `tests/ui_test.c`, `tests/upreset_test.c`
- Untracked: `tests/m1_config_test.c`, `tests/m1_scaffold_test.c`, `tests/persist_r6r7_test.c`

`git diff --stat`: 15 files changed, 266 insertions(+), 69 deletions(-).

## Environment

- **Host OS**: Windows (win32). MSVC available; no host GCC/Clang/MinGW/Docker.
- **WSL**: Ubuntu-22.04 available and working (`gcc (Ubuntu 11.4.0-1ubuntu1~22.04.3) 11.4.0`, `Python 3.10.12`).
- **AC79 SDK**: found at `/home/arbib/ac79` in WSL; `uboot.boot` present at `/home/arbib/ac79/cpu/wl82/tools/uboot.boot`. Build used `AC79_SDK=/home/arbib/ac79`.
- **JieLi toolchain**: `/home/arbib/.jieli/toolchain` (clang present).
- **MSVC shadow**: used only for preliminary signal; not acceptance evidence.

## Evidence Table

| Gate | Required evidence | Status | Evidence / Notes |
|---|---|---|---|
| Engine ID stability | Four configuration tests | PASS | `m1_config_test` PASS in 4 configs (`SLICE/M1=0/0,1/0,0/1,1/1`); confirmed by full tests9. |
| EDIT-layer compatibility | GCC UI tests | PASS | EDIT overflow fixed: engines on white keys `0..NENG_SHOWN-1`, INIT white `LY_INIT=NENG_SHOWN`, CLEAN 11th black key `LY_CLEAN=10` (F#5). ui155 PASS; CLEAN chip lint spill found/fixed; tests9 PASS. |
| Serialization | Project and preset tests | PASS | `m1_scaffold_test`, project/upreset serialization covered; tests9 PASS. |
| R6-to-R7 migration | Host and hardware evidence | **BLOCKED / HARDWARE FAIL** | Host: `persist_r6r7_test.c` PASS. Genuine R6 settings backup captured from connected v1.6.1 device before flash: obj_1 2332 B magic `0x50455236` (PER6/R6), backup sha256 `e06f97d11dc0cdfc8d8d10889ba5784374b1ba874f1429166d846e8d29d79569` at `C:\Users\arbib\AppData\Local\Temp\opencode\fm1_backup_20260530_v161\`. Build9 flashed but device crashes on boot ("Arbi MPE 1 Crash"); **no migration/power-cycle persistence evidence possible.** Backup is musical/settings data, not raw firmware image. | (no physical device evidence in this session). |
| ED_INFO | Actual external client test | **BLOCKED / HARDWARE FAIL** | In-tree web editor updated for M1/NENGINES 15. Pre-flash device (v1.6.1, NENG 14) probe worked. Build9 authorized flash (fwsc sha256 `5b802e37d912104cbea9ccbb6c41d240244386fbba265012102e9b36dab7678c`) reached `writing 100%`, then `restarting`, then installer reported `error: the FM-1 did not come back: power-cycle it` (log: `C:\Users\arbib\AppData\Local\Temp\opencode\build9_flash.log`). After power cycle, user observed: Image splash → red screen "Arbi MPE 1 Crash" → black. Host sees no VID_1209:PID_0001, no COM3, no Felucca MIDI. **No Build9 ED_INFO capture possible.** No further flash/recovery attempted. |
| Full host suite | Complete GCC test results | **PASS** (Build10/tests10c) | `tests10c` (`/home/arbib/p21_run_tests10c.log`, WSL Ubuntu-22.04 gcc 11.4.0, AC79_SDK=/home/arbib/ac79, JIELI_TOOLCHAIN=/home/arbib/.jieli/toolchain): `ALL HOST TESTS PASSED`, `EXIT=True`. tests10/10b invalid (null-byte truncation). |
| Normal target build | AC79 build output | PASS (Build10 candidate) | `felucca.bin` 579696 B `sha256 91807052a78f802ce3ce0d8af780692515cca0ed39c02fbea1a17978eeea9415`; `felucca.fwsc` 610304 B `sha256 6b441cca90b62861345c2813f2d353f4bf0e4127955ebc1027ad2583d3d9feef`; `ota.bin` 7148 B `sha256 0a72587835bcf79a001a77580a3af34cf69dfdf414ef5105f67f9c2c3c7f7455`. (`/home/arbib/p21_build10.log`). |
| Target budget | Actual budget report | PASS (Build10) | `python3 tests/target_budget.py` PASS (`BUDGET_EXIT=True`, `/home/arbib/p21_budget10.log`), no over-budget. |
| Bluetooth/G2 | BT build and resource measurements | BLOCKED | `AC79_BT_SDK` not provided; BT-specific SDK dirs/libs not verified. No `FELUCCA_BT=1` build or measurements. |
| Golden regression | GCC regression results | **PASS** (tests10c) | 3 regress runs: `98 golden renders (0 changed, 0 gone), 0 health failures, 0 voice/routing checks failed, 0 CPU entries over budget (0 notes), 0 crashes`. |
| UNAVAIL indicator | Explicit decision | PASS (approved + implemented) | User approved persistent UNAVAIL indicator. Implemented in `ui_draw.c` (EDIT/PRESETS engine status shows UNAVAIL when unavailable) and render guarded in `voice.c` (`eng_avail && e->render`). Focused tests: `m1_config_test` PASS in 4 configs, `ui155_test` PASS; full tests9 PASS. No DSP behavior added. |

## Acceptance Decision

**Phase 2.1 is NOT ACCEPTED.**

### Closed (software/host/target evidence, pre-crash-fix Build10)
- Full GCC host suite: **PASS** (tests10c, `ALL HOST TESTS PASSED`, EXIT=True, `/home/arbib/p21_run_tests10c.log`).
- Golden regression: **PASS** (98/0 changed/0 gone/0 health/0 voice-routing/0 CPU over budget/0 crashes, 3 runs).
- Normal AC79 build + target budget: **PASS** (Build10, hashes recorded).
- M1 config matrix, EDIT-layer fix, UNAVAIL indicator, migration host tests: **PASS**.
- Genuine R6 device backup captured/verified before flash.

### Build11 software gates (modified source, post-crash-fix) — PASS
- **Fix:** `firmware/src/midi_learn.c` `ml_poll()` NULL-binds `ml_io=ui.ml.io` before `ml_heard` deref (proven Build10 boot crash: DBG bit 4 AXI read invalid on NULL page).
- **tests11:** `ALL HOST TESTS PASSED`, `EXIT=True`, `/home/arbib/p21_run_tests11.log`. Golden: 3 runs `98 renders, 0 changed, 0 gone, 0 health failures, 0 voice/routing checks failed, 0 CPU entries over budget (0 notes), 0 crashes`.
- **AC79 Build11:** PASS, `/home/arbib/p21_build11.log`. `build/felucca.bin` 579708 B `sha256 031a05386914eb362a0ffea15045f5fc4be5fd721b39215b3711d8b158f4d1e7`; `build/felucca.fwsc` 610304 B `sha256 6f6634b8cfcf898ff1c3e19d9940a3bd2e8eab1b06047880f56583fe0536a7d6`; `build/loader/ota.bin` 7148 B `sha256 0a72587835bcf79a001a77580a3af34cf69dfdf414ef5105f67f9c2c3c7f7455`.
- **Target budget:** PASS, `BUDGET_EXIT=True`, `/home/arbib/p21_budget11.log`, no over-budget entries.
- **Hardware:** not flashed. Previous Build10 flash authorization does not apply to Build11.

### Critical hardware failure / crash investigation
- **Build9 physical boot: FAILED**. Authorized flash of Build9 fwsc (`sha256 5b802e37d912104cbea9ccbb6c41d240244386fbba265012102e9b36dab7678c`) wrote 100%, installer restart error "did not come back: power-cycle it" (`C:\Users\arbib\AppData\Local\Temp\opencode\build9_flash.log`). After power cycle, FM1 shows Image splash → red screen "Arbi MPE 1 Crash" → black; host no longer enumerates VID_1209:PID_0001/COM3/Felucca MIDI. User later reflashed stock V15; device recovered.
- **Build10 HW BOOT FAIL:** Authorized flash (2026-12-01) reached 100%, installer reported "did not come back: power-cycle it" (`C:\Users\arbib\AppData\Local\Temp\opencode\build10_flash.log`). User reported red crash screen: `ARBI MPE1 CRASH 00000001 02026B60 00000000 00000010 0201C25A`.

### Build10 crash forensics (2026-12-01)
- **Crash record:** vec=`0x00000001` (CPU exception), PC=`0x02026B60`, emu=`0x00000000`, dbg=`0x00000010`, rets=`0x0201C25A`.
- **PC mapping (`build/felucca.elf`/`.dis`, Build10):** `0x2026b60` is inside `ui_input` (last non-local function label before PC: `ui_input:` at disasm line 49250). Instruction: `2026b60: r8 = 29448752 <fm6_lfo_v : 1c15a30>`. Preceding instructions: `2026b58: r1 = [r11+0]` with `r11=&ml_io`; `2026b5c: r0 = b[++r1=1] (u)` (byte load at `ml_io+1`, i.e. `ml_heard`); `2026b66: if (r0 == 0) goto ...` — this is the inlined body of `ml_poll()` called from `firmware/src/ui_input.c:1533`.
- **RETS mapping:** `0x201c25a` resolves to `panel_enc` (`201c25a: r1 = b[r3+25] (s)`). This is the crash frame's interrupted `rets` field (`fm1_crash.rets=f[25]`), reported factually; not asserted as the faulting caller.
- **DBG_MSG `0x10` meaning (source evidence):** `firmware/hal/fm1_sys.h` comments "AXI read invalid (DBG_MSG bit 4)"; `firmware/hal/fm1_guard.h` states "bus-invalid ... fetch/read/write of unmapped space (NULL page, XIP writes) -> DBG_MSG bits 4, 5, 16..21". Bit 4 = AXI/bus invalid read. Consistent with NULL-page dereference.
- **Root cause (proven):** this sprint changed MIDI LEARN to use `volatile uint8_t *ml_io` defined in `firmware/src/midi_control.c` (BSS NULL at boot) and bound only in `ml_off()`/`ml_toggle()` in `firmware/src/midi_learn.c`; `ml_poll()` reads `ml_heard` (`ml_io[1]`) unconditionally every UI frame. At boot, `ml_io==NULL`, so `b[++r1=1]` reads address 1 -> AXI read invalid (DBG bit 4) -> CPU exception vector 1. This explains Build9/Build10 boot crash symptom class.
- **Minimal correction (applied, uncommitted):** `firmware/src/midi_learn.c` `ml_poll()` now binds `ml_io = ui.ml.io` if NULL before dereferencing `ml_heard`. No MIDI behavior change, no DSP, no engine/ID/layout changes. Targeted `midi_control_test` and `mod_test` PASS after fix.
- **Validation status:** tests11 PASS, Build11 AC79 PASS, target budget PASS (see Build11 software gates section). No hardware flash authorized/performed.

### Remaining mandatory blockers
| Blocker | Status | Shortest next action |
|---|---|---|
| Build11 software gates | **PASS** | tests11 PASS, Build11 AC79 PASS, budget PASS. New candidate ready for *separate* explicit flash authorization only. |
| ED_INFO external Build11/M1 validation | **PASS (MIDI SysEx capture)** | 2026-12-01, `FM-1_900 [running]` port `Felucca 15`, VID_1209:PID_0001. Read-only INFO cmd 1 (`F0 7D 46 4C 01 F7`) via mido; raw saved `docs/build11_ed_info_raw.json`. Decoded: `FELUCCA v1.6.1`, NENG=15, PCOUNT=111, GCOUNT=27, NSTEP=64, PE0=103, NTRK=4, CHAIN=16. Engines: 0 ANALOG,1 -,2 PHASE,3 LOFI,4 SAMPLE,5 VOICE,6 TRIO,7 WHEEL,8 GRAIN,9 PHYS,10 DRUM,11 NOISE,12 FM6,13 SLICE,14 M1. IDs 0–12 unchanged; SLICE=13, M1=14 present. Tagged caps present in raw (uiCaps, motion, backup, factory/bank, song, menu, ratchet, locks, nudge, sections, voice bank, learn, cond, custom palette). **Note:** captured via direct MIDI SysEx (same protocol as web editor uses), not by clicking through browser UI; raw response preserved. |
| R6→R7 physical reboot persistence | **PASS (Option 1, host-converted)** | 2026-12-01 Build11. Genuine R6 obj1 (PER6, 2332 B, sha `e900cfc9...c6b8`) preserved; pre-test Build11 id1 backup `242e9ba7...cc67`. Host converted using real `settings_persist.c` settings_import/export (no rewrite): R7 2364 B sha `8d178862...dedd`, gest_tab/glob/mpe_more/gest_rt/ml(from f14)/f14-cleared match baseline. BACKUP_PUT id1 only wrote converted R7; readback identical. After physical power cycle (user-confirmed normal boot), readback identical. Second save+readback identical. Logs: `r6_persist_log.jsonl`. **Note:** direct raw-R6 BACKUP_PUT rejected by editor_backup size/magic check (rc 1); validated path is host-converted R6 migration + R7 BACKUP_PUT persistence. |
| BT/G2 build + resource measurements | BLOCKED | Provide `AC79_BT_SDK` (d179b44-compatible); run isolated `FELUCCA_BT=1` build and record measurements. |

No M1 DSP / Phase 3 work started.

## Files Changed (current)

Firmware: `firmware/src/category.c`, `core.h`, `engines.c`, `favorites.c`, `midi_control.c`, `midi_learn.c`, `project.c`, `settings_persist.c`, `ui_layer.c`, `upreset.c`
Tests: `tests/m1_config_test.c`, `tests/m1_scaffold_test.c`, `tests/persist_r6r7_test.c`, `tests/regress.c`, `tests/run_tests.sh`, `tests/ui155_test.c`, `tests/ui_test.c`, `tests/upreset_test.c`
Docs/Web: `docs/M1_DECISION_RECORD.md`, `docs/ARBI_MPE_1_PHASE_2_1_ACCEPTANCE.md`, `web/EDITOR_PROTOCOL.md`, `web/editor.html`, `web/test_web.mjs` (Windows path fix for test harness)

## Known Test-Environment Caveats

- MSVC shadow ui_test showed 3 recurring failures in all configs: two FM6 bit-for-bit energy comparisons (very close) and HELP hint width (no-raqm font metrics). Treated as env artifacts pending GCC confirmation.
- `test_web.mjs` Windows run failed due `python3` app alias and Windows temp-path arg handling when calling `fm1_sample_upload.py`; not an ED_INFO/M1 protocol regression. `test_backup.mjs` passed.
- Full GCC `tests/run_tests.sh` was interrupted twice by host-test compile/link issues exposed by M1 scaffolding: (1) `persist_r6r7_test.c` `kv_curve` type stub conflict - fixed; (2) `settings_test.c` missing `ml_tab_resolve` definition - fixed. Suite relaunched after each fix; completion pending.
