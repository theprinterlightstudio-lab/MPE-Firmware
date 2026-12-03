# M1 Decision Record

## Status

Phase 2.1 closure record. This file records decisions and pending approvals relevant to M1 integration; it does not authorize Phase 3 DSP work.

## Locked / Preserved

- **Engine ID**: M1 = 14 (`ENGI_M1`), stable. SLICE = 13. NENGINES = 15.
- **Config flag**: `FELUCCA_M1` controls M1 availability/visibility; `FELUCCA_M1=0` remains a compatibility build.
- **No DSP in Phase 2.1**: M1 scaffold is silent by design. No synthesis, MIDI behavior, or audio-path changes were made for M1 sound generation.
- **R6→R7 settings migration**: MIDI Learn moved from `favorites.factory[14]` to `favorites.ml`. R6 import migrates ML, clears old `factory[14]`, preserves unrelated favorites, upgrades magic to R7; idempotent reload/export verified in host test.

## EDIT Layer Compatibility Fix (Phase 2.1.1)

- **Problem**: with `FELUCCA_FM4=1` and `FELUCCA_M1=1`, `NENG_SHOWN=15` made `LY_CLEAN = LY_INIT+1` overflow the 16 white keys and caused overlay/cell overflows.
- **Chosen mapping**:
  - Engines: white keys `0..NENG_SHOWN-1` (F3 upward, existing order).
  - INIT: white key `LY_INIT = NENG_SHOWN` (max 15/G5).
  - CLEAN: 11th black key, place `LY_CLEAN = 10` (F#5), outside DRUM EQA black-key places `0..7`.
- **Rationale**: preserves all engine IDs, keeps M1 visible when enabled, preserves CLEAN and INIT functionality, supports `FELUCCA_M1=0/1`, does not remove existing controls. Black key 10 is available and does not conflict with DRUM quick actions.
- **Compile-time guards**: `ly_white_fits`, `ly_black_fits`, `ly_map_fits`.

## Pending Approval — Persistent UNAVAIL Indicator

**Status: PENDING APPROVAL. Do not implement without explicit approval.**

- **Proposed behavior**: compact persistent `UNAVAIL` label in the existing track/engine status area when an engine is recognized but `!eng_avail()`.
- **Track behavior**: remains selectable, navigable, and inspectable; must not render, must not produce invalid audio, and must not alter existing available-engine UI behavior.
- **Scope constraint**: minimal, non-disruptive; no layout redesign; use existing status area if available.

**Approval question:**
> Do you approve the proposed persistent `UNAVAIL` indicator (compact label in the existing track/engine status area), while keeping the track selectable and inspectable but preventing rendering when M1 is unavailable?

## Open Validation Items

- Full GCC/AC79 `tests/run_tests.sh` on canonical source.
- Normal AC79 target build and `tests/target_budget.py` evidence.
- ED_INFO actual external client compatibility (in-tree web editor updated; external clients untested).
- BT/G2 build with `FELUCCA_BT=1` and real resource measurements.
- Genuine R6→R7 on-target persistence/reboot proof.

## Waiver — BT/G2 build measurements (2026-12-03)

- **Decision (Arbi, 2026-12-03):** the `FELUCCA_BT=1` build and its resource measurements are **WAIVED** for Phase 2.1.
- **Reason:** Bluetooth for ARBI MPE 1 is handled by FM Buddy, not by this firmware; the AC79 BT SDK libraries are not available. The BT build code stays in the tree but is not shipped.
- **Effect:** BT/G2 is no longer a Phase 2.1 gate. Phase 2.1 closes once the remaining HOME FILTER acceptance (fresh AC79 build + full regression + budget) passes.

## Repository authority (2026-12-03)

- `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator` is the only canonical repository. Its git metadata lives in its own `.git` folder. No build, test, doc or path references any other copy.
