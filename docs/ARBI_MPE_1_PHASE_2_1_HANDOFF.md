# ARBI MPE 1 — Phase 2.1 Sprint Handoff

**Date:** 2026-12-01  
**Worktree:** `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator`  
**Branch:** `m1-oscillator` | **HEAD:** `0a0df82` (dirty/uncommitted; do not reset/clean/stash/commit/merge)  
**Scope:** Phase 2.1 closure/validation only. No Phase 3, no M1 DSP/synthesis behavior, no MIDI behavior changes.

## 1) Current status

**Phase 2.1 is NOT ACCEPTED.** Build11 passed software gates, flashed successfully, boots/enumerates, ED_INFO PASS, and R6->R7 physical persistence PASS (Option 1, host-converted genuine R6 via real settings_import; BACKUP_PUT id1 only; power-cycle/idempotence verified). **Remaining blocker:** BT/G2 `FELUCCA_BT=1` build + resource measurements (blocked on missing AC79 BT SDK). No DSP/Phase 3.

## 2) What changed in this sprint

- **MIDI LEARN regressions fixed:** `ml_tab_resolve` externalized in `midi_control.c`; `favorites_ml_bind()` in favorites; stale `favorites.factory[14]` cleared/replaced by `favorites.ml`; `ml_io` NULL-deref guarded/bound. `midi_control_test`/`mod_test` pass.
- **UNAVAIL indicator (approved):** compact persistent `UNAVAIL` in EDIT/PRESETS when M1 selected but unavailable (`ui_draw.c`); render guard prevents unavailable engine rendering (`voice.c`: `eng_avail && e->render`). No DSP behavior.
- **EDIT-layer overflow/CLEAN lint:** engines on white keys `0..NENG_SHOWN-1`, INIT on `LY_INIT=NENG_SHOWN`, CLEAN on 11th black key `LY_CLEAN=10` (F#5). Compile-time guards added. CLEAN chip layout adjusted to pass `ui_render`/`ui_render_fm4` lint.
- **R6->R7 on-disk layout migration fix (Build10 crash-fix candidate):** `settings_persist.c` now relocates tail (`gest_tab`, `gest_glob`, `mpe_more`, `gest_rt`) by 32 bytes before reading when importing legacy layouts without `favorites.ml` (old6 R6, old5, old3/old2 with tail). Uses overlap-safe backward copy. `tests/persist_r6r7_test.c` hardened to build real R6 on-disk layout and verify tail preservation + idempotence.
- **Build10 boot crash forensics/fix (2026-12-01):** Crash `vec=00000001 pc=02026B60 emu=00000000 dbg=00000010 rets=0201C25A`. PC maps to `ui_input` inlined `ml_poll()` byte read of `ml_heard` via `ml_io` pointer; `ml_io` was BSS NULL at boot after MIDI LEARN refactor bound it only in `ml_off/ml_toggle`. DBG bit 4 = AXI/bus invalid read (fm1_guard.h/fm1_sys.h). Fix: NULL-bind `ml_io=ui.ml.io` in `ml_poll()` before deref. Targeted `midi_control_test`/`mod_test` PASS. Full tests11 running.
- **Acceptance doc updated:** `docs/ARBI_MPE_1_PHASE_2_1_ACCEPTANCE.md`.

## 3) Evidence / artifacts

### Builds
| Build | Status | Artifacts | Notes |
|---|---|---|---|
| Build9 | PASS build/budget, **HW BOOT FAIL** | `felucca.bin` 579636 B `sha256 72af064f97da2dfb67133fb64fa6c8a1ac70ab5665882ea02d32e01b364f4aa9`; `felucca.fwsc` 610304 B `sha256 5b802e37d912104cbea9ccbb6c41d240244386fbba265012102e9b36dab7678c`; `ota.bin` 7148 B `sha256 0a72587835bcf79a001a77580a3af34cf69dfdf414ef5105f67f9c2c3c7f7455` | Installed on FM1 (authorized); wrote 100%, restart failed to enumerate. Device showed Image splash -> red "Arbi MPE 1 Crash" -> black. User reflashed stock V15. |
| Build10 (candidate) | PASS build/budget/tests10c, **HW BOOT FAIL** | same hashes as above. Authorized flash reached 100%, restart "did not come back" (`C:\Users\arbib\AppData\Local\Temp\opencode\build10_flash.log`). User reports crashed firmware; no FM1 USB/MIDI enumerated. No recovery attempted by agent. R6 tail-layout fix insufficient. |

Logs: `/home/arbib/p21_build9.log`, `/home/arbib/p21_budget9.log`, `/home/arbib/p21_build10.log`, `/home/arbib/p21_budget10.log`.

### Host tests
| Run | Result | Log | Notes |
|---|---|---|---|
| tests9 | **PASS** | `/home/arbib/p21_run_tests9.log` | `ALL HOST TESTS PASSED`, `EXIT=True`. Golden: 98 renders, 0 changed, 0 gone, 0 health failures, 0 voice/routing checks failed, 0 CPU entries over budget, 0 crashes. |
| tests10 | **INCOMPLETE/INVALID** | `/home/arbib/p21_run_tests10.log` | Aborted/truncated after `slice: all checks ok` (null-byte tail), no PASS/FAILED stamp. Standalone `sample_test` PASS. |
| tests10b | **INCOMPLETE/INVALID** | `/home/arbib/p21_run_tests10b.log` | Truncated after `persistence test passed` (null-byte tail), no PASS/FAILED stamp. |
| tests10c | **PASS** | `/home/arbib/p21_run_tests10c.log` | `ALL HOST TESTS PASSED`, `EXIT=True`. Golden: 98 renders, 0 changed, 0 gone, 0 health failures, 0 voice/routing checks failed, 0 CPU entries over budget, 0 crashes (3 regress runs). |

Targeted post-fix PASS: `persist_r6r7_test`, `m1_scaffold_test`, `m1_config_test` (4 configs `SLICE/M1=0/0,0/1,1/0,1/1`), `settings_test`, `ui155_test`.

### Device backup (preserved)
- **Path:** `C:\Users\arbib\AppData\Local\Temp\opencode\fm1_backup_20260530_v161\`
- **Files:** `backup.json`, `meta.json`, `obj_*.bin`
- **backup.json sha256:** `e06f97d11dc0cdfc8d8d10889ba5784374b1ba874f1429166d846e8d29d79569`
- **Source device:** FM1 VID_1209:PID_0001, COM3, MIDI Felucca; ED_INFO `FELUCCA v1.6.1, NENG 14, PCOUNT 111, GCOUNT 27, NSTEP 64, PE0 103`, engines 0–13 no M1.
- **R6 proof:** obj_1 settings 2332 B, magic `0x50455236` (PER6/R6), CRC verified. Musical/settings archive only; **not** a raw firmware image.
- **Recovery available:** stock V15 `G:\FM1 Emulated\FM1 Dev\FMBuddy2-Guitar-Stage1\sim\sd\fm1\v15-FM-1.fwsc` sha256 `db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a`.

### Hardware
- Build9 flash: authorized, wrote 100%, restart did not re-enumerate; after power cycle user observed "Arbi MPE 1 Crash" red screen then black; host lost USB/MIDI. No recovery writes by agent. User reflashed stock V15; device currently enumerates as `FM-1_015 [running] port: FM-1 Midi 15/16`.
- Build10: **flashed (authorized)**, 100% write then "did not come back"; user reports crashed firmware, host sees no FM1 USB/MIDI. No recovery by agent.

## 4) Gate status

| Gate | Status | Evidence / next action |
|---|---|---|
| Full GCC suite + golden | **PASS (tests10c)** | `ALL HOST TESTS PASSED`, `EXIT=True`, golden 98/0 changed/0 gone/0 health/0 voice-routing/0 CPU over budget/0 crashes. |
| Normal AC79 build | **PASS (Build10)** | Build10 hashes above. |
| Target budget | **PASS (Build10)** | `/home/arbib/p21_budget10.log`. |
| M1 config/EDIT/UNAVAIL/serialization | **PASS** | Focused tests + tests9. |
| R6->R7 host migration | **PASS (improved)** | Real on-disk R6 layout fix + idempotence/tail checks. |
| ED_INFO external Build10/M1 | **BLOCKED** | After clean tests10c + authorized Build10 flash: capture web-editor/WebMIDI ED_INFO (NENGINES 15, IDs 0–13 unchanged, M1 ID 14, order/offsets). |
| R6->R7 physical reboot persistence | **BLOCKED** | After booting Build10: genuine R6 source, migrate, save, physical power-cycle, verify idempotence. |
| BT/G2 build + measurements | **BLOCKED** | Needs `AC79_BT_SDK` (d179b44-compatible) with BLE dirs/libs. |
| Build10 boot crash root cause | **PROVEN + fixed in Build11** | `ml_io` NULL deref in `ml_poll()` (`firmware/src/midi_learn.c`). Minimal NULL-bind fix. |
| Build11 software gates | **PASS** | tests11 `ALL HOST TESTS PASSED`/EXIT=True/golden 98/0/0/0/0/0 (`/home/arbib/p21_run_tests11.log`); Build11 AC79 PASS (`/home/arbib/p21_build11.log`), budget PASS (`/home/arbib/p21_budget11.log`). bin 579708 `031a05386914eb362a0ffea15045f5fc4be5fd721b39215b3711d8b158f4d1e7`, fwsc 610304 `6f6634b8cfcf898ff1c3e19d9940a3bd2e8eab1b06047880f56583fe0536a7d6`, ota 7148 `0a72587835bcf79a001a77580a3af34cf69dfdf414ef5105f67f9c2c3c7f7455`. |
| ED_INFO external Build11/M1 | **PASS (MIDI SysEx)** | `docs/build11_ed_info_raw.json`: NENG=15, PCOUNT=111, GCOUNT=27, NSTEP=64, PE0=103; IDs 0-12 unchanged, 13 SLICE, 14 M1. |
| R6->R7 physical persistence | **PASS (Option 1)** | Genuine R6 obj1 host-converted via real settings_import/export to R7; BACKUP_PUT id1 only; readback identical; survived physical power cycle; second save/readback identical. Direct raw-R6 BACKUP_PUT not supported by editor_backup size check (rc 1). |
| BT/G2 build + measurements | **BLOCKED** | Needs `AC79_BT_SDK`. |

## 5) Key files touched (this phase)

- `firmware/src/settings_persist.c` — R6->R7 tail relocation fix.
- `firmware/src/ui_layer.c` — EDIT mapping/CLEAN chip lint fix.
- `firmware/src/ui_draw.c` — UNAVAIL indicator.
- `firmware/src/voice.c` — unavailable render guard.
- `firmware/src/midi_control.c`, `firmware/src/favorites.c`, `firmware/src/midi_learn.c` — MIDI LEARN/ml_io binding; **ml_poll NULL-bind boot crash fix**.
- `tests/persist_r6r7_test.c`, `tests/m1_config_test.c`, `tests/m1_scaffold_test.c` — M1/migration tests.
- `docs/ARBI_MPE_1_PHASE_2_1_ACCEPTANCE.md`, `docs/M1_DECISION_RECORD.md`, this handoff.

## 6) Next actions (in order)

1. **BT/G2 blocker:** locate/provide matching AC79 BT SDK (btctrler.a, btstack.a, crypto_toolbox_Osize.a, lib_ccm_aes.a, wl_rf_common.a, bt_profile_config.c, lib_btctrler_config.c, lib_btstack_config.c, headers). Do not mix SDK versions. Once available, run isolated `FELUCCA_BT=1` build and record resource measurements.
2. **Editor/backup compatibility note:** direct raw-R6 settings BACKUP_PUT is rejected by current editor_backup size/magic check (rc 1). This does not invalidate the proven on-device migration path; consider a separate compatibility decision if R6 backup restore via editor is required.
3. With BT/G2 evidence or formal documented waiver, Phase 2.1 can be formally closed. No M1 DSP/Phase 3 until closure.

## 7) Safety notes

- Do not flash/erase/overwrite FM1 without verified backup and explicit authorization.
- Do not claim ED_INFO external validation, BT/G2, or R6->R7 physical persistence without actual evidence.
- Preserve dirty worktree; no reset/clean/stash/commit/merge unless explicitly requested.
- Original R6 backup and V15 recovery package remain intact.