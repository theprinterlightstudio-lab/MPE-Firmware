# ARBI MPE 1 — Sprint Handoff 2026-12-08 (FM1 crackle + orbit fix)

**Repo:** `G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator`
**Branch:** `main` | **Base:** `a39fd7a` (Stream Deck plugin 1.8...)
**Scope:** Port the SMK37-proven audio/orbit stability fixes to original FM-1 (no knob/button assignment changes).

## Status

- **FM1 audio crackle/overload fix: BUILT (hardware verification pending).**
- **FM1 orbit flicker fix: BUILT (hardware verification pending).**
- **Velocity curve spline / LAYER(OMNI/SPLIT) / level-smoothing:** implemented in SMK37 repo, but **not ported to FM1 in this sprint**. FM1 is XIP-tight; a minimal preset velocity-curve port overflowed XIP (~152 B over on top of the limiter fix) and was reverted to keep FM1 building. Needs a size-aware FM1 implementation.

## Changes (this sprint)

- `firmware/src/fx.c`
  - Replaced old per-sample limiter + full-signal `softclip()` master stage with a Sloop-style **lookahead limiter** (`lim_block`) + **linear-then-knee** output (`knee()`).
  - Tuned for headroom (`LIM_TH 20000`, `KNEE 16384`), lookahead delay `LIM_D=64` (FM1 size-safe).
  - USB LEVEL FIXED path preserved (mix at full level, DAC scaled post-tap after limiter). No separate USB/DAC limiter buffers in FM1 (XIP size constraint).
  - No MPE/UI/storage/knob/button assignment changes.
- `firmware/src/ui_graph.c`
  - `orb_full()` now redraws both halves each pass (removes top/bottom alternation flicker).

## Build evidence

- Command (WSL): `export JIELI_TOOLCHAIN=/home/arbib/.jieli/toolchain; export AC79_SDK=/mnt/c/Users/arbib/fw-AC79_AIoT_SDK_V1.2.1; python3 tools/build.py`
- Result: **PASS** (link OK)
- Artifacts:
  - `build/felucca.bin` — 581556 B, SHA256 `DADD19A5764DCB1E66B257F5242B95C084134A2F98DA16ABC675704D2657A2EC`
  - `build/felucca.fwsc` / `build/ARBI-MPE-1.fwsc` — 610304 B

## Hardware verification needed (not run)

- Crackle/noise before/after fix (vel 40/127, 1/4 notes, FX off, USB FIXED off/on).
- `felucca_dbg` (`late/max_us/cpu_q8/halves`) on the exact flashed build ELF before concluding CPU vs gain staging.
- Orbit display stability (FULL/49), no regression.
- MPE, normal MIDI, knobs/buttons, USB audio, master/track levels unchanged in behavior.

## Not in this commit / follow-up

- Port velocity sensitivity curve (preset/spline) to FM1 with XIP-safe implementation (SMK37 reference: `core.h` vcurve model, `keyvel.c` post-sense transform, `ui_graph.c/ui_input.c` KEYS page, `settings_persist.c` migration).
- Port LAYER/OMNI/SPLIT (local non-MPE keybed only) with XIP-safe UI/state.
- Port per-block track level smoothing (fader zipper) if XIP budget allows.
- SMK37-only control remaps must not be ported to FM1.
