# ARBI MPE 1 — HOME FILTER Validation: Sprint Update & Handoff (BLOCKED)

**Date:** 2026-12-02 (updated context)  
**Repo (authorized):** `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator`  
**Branch (expected):** `m1-oscillator`  
**HEAD (expected):** `0a0df82` (verify at time of recovery; do not assume unchanged without verification)  
**Forbidden:** `G:\Arbi Backup\FM1 Dev\FM1 MPE` (backup/non-authorized metadata/source for this work). Do **not** build/test/edit from or copy/sync to it.

---

## 1) Executive status

- **HOME FILTER (code/test evidence so far):**  
  - Structural audit: **PASS** (prior).  
  - Focused `tests/home_filter_test.c`: **PASS** (compiled/run independently earlier; exit 0, 0 failures). Coverage includes resolver/page_desc mapping, UNAVAIL, dynamic labels, engine switching, common `P_ED_FLT` target, M1 scaffold cases, and HOME page identity/cycle as recorded in prior reports.
- **Build/test acceptance (fresh AC79 target + full regression + resource budgets):** **PENDING/BLOCKED** by environment and by a **critical Git metadata authority issue** (below).
- **Overall:** **BLOCKED — GIT METADATA AUTHORITY** (do not attempt automated Git recovery).

---

## 2) Critical blocker: Git worktree metadata points into forbidden backup

### Observed (read-only)
- In the canonical working tree `m1-oscillator`, the file `.git` contains:
  - `gitdir: G:/Arbi Backup/FM1 Dev/FM1 MPE/recovery/ARBI-MPE-1/.git/worktrees/m1-oscillator`
- From **Windows (PowerShell)**, Git commands were previously observed working in that tree context in earlier steps; however, this is an **isolation violation** (metadata under forbidden backup path).
- From **WSL (Ubuntu-22.04, Linux x86_64)**, `git` operations in `/mnt/g/FM1 Emulated/FM1 Dev/FM1 MPE/m1-oscillator` fail with errors referencing that backup `.../.git/worktrees/m1-oscillator` path (not a usable git repo from WSL). This prevents reliable build/test workflows that depend on repo state in that environment.

### Impact
- Cannot treat the current Git state as safely authorized across environments.
- No fresh builds/tests should proceed until metadata ownership/location is corrected and verified in **both Windows and WSL**.

### Hard rules (do not violate)
- **Do not** edit `.git`, move metadata, recreate worktrees, or change repo config without explicit human authorization after a forensic review.
- **Do not** delete/move backup metadata until contents and recovery path are verified.
- **Do not** run `git clean/reset/stash`, discard/overwrite dirty changes, or touch untracked files.
- **Do not** build, test, install, package, flash, commit, or modify sources during recovery work except read-only inspection approved here.

---

## 3) Verified environment notes (read-only)
- **WSL:** Ubuntu-22.04, stopped earlier then checked; **Linux x86_64**, Bash present, Python 3.10.12 present.
- **JieLi toolchain (existing, do not re-download):** `C:\Users\arbib\.jieli\jieli-linux-toolchains-20260730.1` contains `pi32v2/bin/clang` (present). Default `~/.jieli/toolchain` symlink/junction missing in prior checks.
- **AC79 SDK (verified earlier):** `G:\FM1 Emulated\FM1 Dev\AC79_SDK\fw-AC79_AIoT_SDK`, commit/tag noted **`d179b44 AC79NN_SDK_V1.2.1_2023-12-13`**; required packaging deps previously verified present/hashes recorded in prior reports. Do **not** replace SDK binaries.
- **Docker (Windows):** not detected in prior checks; `build.sh` requires Docker on non-Linux x86_64 hosts. **Preferred path after Git fix:** WSL2 Linux x86_64 (native), avoiding Docker if toolchain usable.

---

## 4) Dirty worktree preservation (must remain intact)
The following were reported preserved in the canonical tree (do not discard):
- **Modified (tracked, examples from status):** `firmware/src/category.c`, `firmware/src/core.h`, `firmware/src/engines.c`, `firmware/src/favorites.c`, `firmware/src/midi_control.c`, `firmware/src/midi_learn.c`, `firmware/src/params.c`, `firmware/src/project.c`, `firmware/src/settings_persist.c`, `firmware/src/ui_draw.c`, `firmware/src/ui_layer.c`, `firmware/src/upreset.c`, `firmware/src/voice.c`, `tests/midi_control_test.c`, `tests/regress.c`, `tests/run_tests.sh`, `tests/settings_test.c`, `tests/ui155_test.c`, `tests/ui_test.c`, `tests/upreset_test.c`, `web/EDITOR_PROTOCOL.md`, `web/editor.html`, `web/test_web.mjs` (plus any others shown in `git status` at verification time).
- **Untracked (must keep):** e.g. `docs/ARBI_MPE_1_PHASE_2_1_ACCEPTANCE.md`, `docs/ARBI_MPE_1_PHASE_2_1_HANDOFF.md`, `docs/M1_DECISION_RECORD.md`, `docs/build11_ed_info_raw.json`, `tests/home_filter_test.c`, `tests/m1_config_test.c`, `tests/m1_scaffold_test.c`, `tests/persist_r6r7_test.c` (and this file once added). Exact set must be re-verified before/after any recovery action.

---

## 5) Required recovery phase (human-authorized; no autonomous Git changes)
**Goal:** Git metadata lives outside `G:\Arbi Backup\...`, working tree remains the authorized physical tree at `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator`, all dirty/untracked content preserved.

### 5.1 Read-only forensic inventory (do first)
Collect (do not modify):
- Contents/meaning of canonical `.git` file.
- Referenced worktree gitdir: `G:/Arbi Backup/.../recovery/ARBI-MPE-1/.git/worktrees/m1-oscillator` (config, HEAD, index refs as applicable).
- Common git dir (`G:/Arbi Backup/.../recovery/ARBI-MPE-1/.git` or its real common dir), branches, refs, objects presence relevant to commit `0a0df82` and branch `m1-oscillator`.
- Confirm commit `0a0df82` exists and matches expected tree intent (record hash/message if visible).

### 5.2 Recovery plan (propose, do not execute without approval)
Choose a safe method (examples to evaluate, not instructions to run blindly):
- Reattach/repoint worktree metadata to an **authorized** git directory (outside backup), preserving index/worktree state, **or**
- Clone/establish an authorized repo copy in the correct location and carefully reapply/preserve the exact dirty state (advanced; higher risk) — only if necessary and approved.
- Ensure `.git` in the canonical working tree points to an authorized gitdir/common dir on an allowed volume/path.

### 5.3 Verification after human-authorized recovery (both Windows and WSL)
All must be true:
- `git rev-parse --show-toplevel` resolves to `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator` (Windows) / equivalent `/mnt/g/.../m1-oscillator` (WSL).
- Branch: `m1-oscillator`.
- HEAD: `0a0df82` (unless a separately authorized decision states otherwise).
- No git path resolves inside `G:\Arbi Backup\...`.
- `git status` works reliably in **both** environments.
- All previously listed modified tracked files remain modified as intended? Or at minimum **no files were discarded/reset**; inventory matches pre-recovery expectations (diffs preserved).
- All listed untracked files still present.

---

## 6) After Git is fixed: resume HOME FILTER acceptance (preferred path)
1. **WSL2 Ubuntu-22.04 (Linux x86_64)** preferred (native build): verify `uname -s/m`, access to `/mnt/g/.../m1-oscillator`, `/mnt/g/.../fw-AC79_AIoT_SDK`, and `/mnt/c/Users/arbib/.jieli/jieli-linux-toolchains-20260730.1`.
2. Set env (example intent): `JIELI_TOOLCHAIN=/mnt/c/Users/arbib/.jieli/jieli-linux-toolchains-20260730.1`, `AC79_SDK=/mnt/g/FM1 Emulated/FM1 Dev/AC79_SDK/fw-AC79_AIoT_SDK`. Ensure Python deps for build (`Pillow`, `fonttools`) in WSL.
3. From canonical repo (no clean/reset): run documented `./build.sh`, capture exit/log and outputs; then `tests/run_tests.sh`, capture results (first failure if any); run any required resource/budget checks per repo docs.
4. **Acceptance (HOME FILTER fully accepted only if):** structural audit PASS + focused `home_filter_test` PASS + fresh AC79 target build PASS + full regression PASS + resource-budget checks PASS. Missing prereqs = BLOCKED, not PASS.

---

## 7) Explicit non-goals / forbidden during this period
- No packaging (`Arbi_MPE1.fwsc`), no flashing/reset, no commits/merges/rebases.
- No R6/R7 persistence changes, no M1 DSP, no Phase 3, no BT/G2 recovery work.
- No replacement of SDK/toolchain binaries from other sources.

---

## 8) Handoff checklist for the human/operator
- [ ] Confirm authorized physical path only: `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator`
- [ ] Approve forensic inventory steps (read-only) on backup-linked gitdir/common dir
- [ ] Approve recovery method (metadata repoint vs controlled reconstruction) with preservation guarantees
- [ ] Verify post-recovery: git identity OK in Windows **and** WSL, no backup paths in git config, dirty tree intact
- [ ] Then proceed with WSL native build + full regression per §6

---

**Prepared by:** OpenCode (Build/Iceman context) autonomous run — **stopped due to Git metadata authority blocker.**