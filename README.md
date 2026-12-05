# ARBI MPE 1

MPE firmware for the **M-VAVE FM-1**, made for the **ROLI Seaboard RISE 2**: every finger its own voice, with Slide,
Press, Lift, Strike and Glide on every sound. Built on [Felucca](https://github.com/hugelton/Felucca) 1.6.1 by
Leo Kuroshita (Hügelton Instruments) and its MPE fork (monch1962/mvave-fm1-mpe, felucca-engines). GPL-3.0.

**Download:** [ARBI-MPE-1-V1.0.fwsc](site/firmware/ARBI-MPE-1-V1.0.fwsc) (raw file:
<https://theprinterlightstudio-lab.github.io/MPE-Firmware/firmware/ARBI-MPE-1-V1.0.fwsc>) ·
**Web suite:** <https://theprinterlightstudio-lab.github.io/MPE-Firmware/>

## Web suite

Everything runs in Chrome or Edge, over USB MIDI. The site is the `site/` folder (built by `web/make_suite.py`):

| Page | What it does |
| --- | --- |
| `index.html` | Home |
| `install.html` | **Web installer**: writes `site/firmware/ARBI-MPE-1-V1.0.fwsc` to the FM-1; back to official V15 with a full backup |
| `editor.html` | **Web editor**: global settings, MIDI / MPE routing, tracks, library, samples, projects, backups |
| `sound.html` | **Sound designer**: every engine, M1 with OSC 3, gesture curves, SAVE IN PLACE (SysEx 82) |
| `seq.html` | **Sequencer**: MPE piano roll (512 steps, gestures per note) or 4 × 64 steps (SysEx 83) |
| `virtual/` | **Virtual FM-1**: the firmware itself in WebAssembly, screen, keys and sound, playable from the Seaboard |

**VIRTUAL FM-1 switch** (top bar of every page): ON, the Editor, Sound Designer and Sequencer talk to the Virtual FM-1
tab instead of the real FM-1, and the installer runs a full dry-run install against a virtual FM-1 that checks every
byte. Nothing is sent to hardware.

### Local tester

Windows: double-click **`ARBI-TESTER.bat`** in this folder, then use http://localhost:8791/ (it opens by itself).
WSL / Linux: `sh arbi-tester.sh`. It rebuilds `site/` from this folder (and the Virtual FM-1 when Emscripten is
installed at `~/emsdk`) and serves it. Close FM Buddy before connecting the real FM-1.

### Publishing

`site/` is committed; `.github/workflows/pages.yml` publishes it on GitHub Pages on every push to `main` that
changes it (Settings > Pages > Source: GitHub Actions, once).

---

# Felucca — MPE fork (the base)

[![License: GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-blue.svg)](LICENSE)

A fork of [hugelton/Felucca](https://github.com/hugelton/Felucca) 1.6.1 that adds **MIDI Polyphonic Expression
(MPE)** to the M-VAVE FM-1: per-note **pitch bend, pressure and timbre** from an MPE controller such as a
LinnStrument. Felucca's engines, sequencer, effects and every other UI page are untouched — the full host test
suite passes on byte-identical golden renders — MPE is an additional MIDI IN routing on top.

The MPE work lives on the **`mpe`** branch (the repo's default branch).

On the FM-1 it shows as **MPE V1.0** (the splash and `MENU > ABOUT`), with Felucca's version and credit below it.

## MPE mode

Select **`MENU > MIDI > MIDI IN`** → **`MPE`** (appended to `CH1-4 / SEL / CH5-8 / CH9-12 / CH13-16 / TRACK`;
value 6). On the same page the **`T1 CHANNEL` row becomes `BASE CH`** in MPE mode: it sets the lower zone's first
member channel, `CH1`…`CH16`, default `CH2`, and the **`T2 CHANNEL` row becomes `BEND RNG`**: the member channels'
pitch-bend range, `0`…`96` semitones, default **48** (the MPE spec's default, and a Seaboard's). A channel's own
RPN 0 overrides it for that channel; setting BEND RNG again applies it to every channel. All three settings are live
(a reboot returns BASE CH to CH2 and BEND RNG to 48).

MPE follows the spec's **single lower zone**: the master channel (1) stays outside, every member channel from
BASE CH upward plays one instrument on the MPE part's voice pool. MPE **takes over** — the MPE part owns the whole
voice budget (NVOICE, 8 by default) in this route.

Per note, per MIDI channel (each channel bends/pressures/timbres only its own voices):

| Dimension | MIDI | What happens |
| --- | --- | --- |
| Pitch | Pitch Bend | per-note bend, BEND RNG (default ±48) or the channel's RPN 0, **0..96 semitones**, applied without smoothing |
| Pressure | Channel Aftertouch | per-note brightness (the voice's filter cutoff), or wherever matrix slots with source `PRES` send it |
| Timbre | CC74 | per-note brightness via the engine's cutoff / MLVL; on FM6 an extra per-voice 1-pole low-pass; or wherever `SLIDE` slots send it |

### Expression in the modulation matrix (Seaboard 5D)

The matrix (the `MOD` page among the `LFO` button's pages: KNOB 1 the slot, KNOB 2 the source, KNOB 3 the destination,
KNOB 4 the amount; four slots per part) has three per-note MPE sources, so each gesture can drive any
destination, and several at once, each slot with its own amount:

| Seaboard gesture | Matrix source | Value |
| --- | --- | --- |
| Strike | `VEL` | the note-on velocity, 0..1 (it already sets the level) |
| Press | `PRES` | the note's own channel aftertouch, 0..1 |
| Glide | (pitch) | the per-note bend above |
| Slide | `SLIDE` | the note's own CC74, bipolar around 64 (the centre is 0) |
| Lift | `LIFT` | the note's release velocity: 0 while held, how fast it was let go after |

**Default expression.** With no slot set, every MPE note already plays expressively (voice.c `env_tick` and
`mpe_expr`):

- **Strike** shapes the attack: velocity 127 runs the part's ATK twice as fast, 32 as set, 1 at two thirds of the
  speed. A harder strike is also brighter (`CUT +20`).
- **Press** swells the note louder and brighter (`AMP +40` and `CUT +30`; an unpressed note plays at about 0.375 of
  its level).
- **Slide** up the key opens the sound, down closes it, the centre leaves it (`CUT +40`).
- **Lift**: a fast lift darkens the release tail (`CUT −30`).

(An Equator-style variant with press-held sustain, lift-set release time and V-shaped slide was tried and set aside
in favour of this feel.)

**A dense MPE stream never overflows the MIDI input ring**: while the ring is a quarter full, a new pitch bend,
channel pressure, poly pressure or CC1 / CC11 / CC74 replaces the newest one of its kind still waiting on its channel
(never across a note of that channel). Before this, five fingers' bend, pressure and CC74 could fill the 64-message
ring, and an overflow releases every note and recentres every channel's bend.
- **Lift** sets the release: a fast lift rings twice as long as REL, a slow one is 1.5 times as short, and a
  note-off without release velocity plays REL as set.

A slot on `PRES`, `SLIDE` or `LIFT` replaces that gesture's default, so it goes only where the slots send it (for
example `SLIDE → E1..E8`, an engine parameter such as a wave or timbre control). A note not played from MPE reads
`PRES` as the part's aftertouch, `SLIDE` as the centre and `LIFT` as 0, and has no default expression.

**MIDI IN starts in MPE** in this fork when there is no saved session to restore at power-on (a first boot, or
`RESTORE LAST` off). A restored session or a loaded project keeps the MIDI IN it was saved with.

### The master channel

The zone's **master channel** (the one below BASE CH: MIDI channel 1 by default) controls the whole MPE part, as the
MPE spec has it:

| Master channel message | What happens |
| --- | --- |
| Pitch Bend | bends every note, on top of each note's own (±2 semitones, or the master's own RPN 0) |
| Channel Pressure | the part's AT (the matrix's `AT` source) |
| CC64 sustain | holds every member channel's notes |
| CC1 / CC11 / CC121 | the part's MODW / EXPR / reset |
| CC107 / CC109 / CC111 (a Seaboard's three faders) | E1 / E2 / E3, the engine's first three knobs |
| CC113 / CC114 (a Seaboard's XY pad) | the engine's brightness / resonance (as CC74 / CC71 map) |
| any other CC | MIDI LEARN and the standard CC map, on the MPE part |

A learned CC wins over the fader and XY defaults. Notes on the master channel are ignored.

Notes pass 1:1 to the MPE part (chord and arp are bypassed) and **record live** as the keys do: arm the part (REC) and play, and each note goes into the steps with its velocity. The per-note bend, pressure and slide are played, not recorded. **Reset All Controllers** (CC121)
and any route or BASE CH change that moves a channel out of the zone release its notes and recentre its
bend, pressure and timbre.

### Playing MPE

Put an MPE controller in a single-zone layout on consecutive channels (e.g. a LinnStrument covering channels
2..16), set `MIDI IN = MPE`, leave `BASE CH` at `CH2`, and play: hold a chord and bend one note — the others
stay put. Most MPE controllers send **RPN 0 = ±48** at configure time; it is honoured over the full 0..96 range.

## Browser emulator (MPE in the browser)

The firmware compiles to WebAssembly, and **Web MIDI input is wired into the real firmware MIDI path**
(`web_midi → midi_enqueue`), so MPE is fully exercisable with no FM-1 and no cable:

```sh
./build.sh                  # build/gen tables first (once)
web/emu/build.sh            # needs Emscripten (emcc); → build/emu/felucca.wasm
python3 -m http.server -d build/emu 8790   # then open http://localhost:8790 in Chrome/Edge
```

Click **Switch on**, allow MIDI access, choose the controller, and set `MIDI IN = MPE` on the virtual panel
(hold **HOME** to open the menu; **ALGORITHM** steps the tabs). Notes: the emulator runs **one core** (the FM-1's
second core is not emulated); USB audio out, the editor protocol, firmware updates and TRS MIDI are not emulated.

**Load an FM6/DX7 bank** with the **Load FM6 bank** button below the panel, or by
dragging the file onto the page (a 4096-byte bank, or the 4104-byte sysex-framed
dump most sites host): the firmware's own staged-bank flow commits it to flash
`0xE7000`, so `FM6 SLOT B1..B32` pick the voices at once — the same file the FM-1's
web editor later flashes. The loaded bank is kept with the emulator's saved flash
across reloads.

## The DX7-bank MPE shortlister

A host tool that reads a standard DX7 bank — the 4096-byte bank the web editor
sends (or the 4104-byte sysex-framed dump most sites host) — scores every
voice's fit under MPE (per-note pitch bend, pressure, CC74 timbre), and can
assemble a new bank from the top picks — so a large DX7 archive collapses to a
shortlist to audition:

```sh
python3 tools/dx7_mpe_bank.py BANK.syx [--top 24] [--json]   # score one bank
python3 tools/dx7_mpe_bank.py scan DIR [--top N] [--json]   # a whole tree, deduped
python3 tools/dx7_mpe_bank.py make OUT.syx DIR [--top 32] [--fill]   # a new bank from the top (--fill: one per category)
```

Signals: LFO pitch-mod depth (built-in vibrato fights per-note bend), fixed-vs-ratio
operators (ratio chords bend in tune), carrier envelope shape → PAD / E.PIANO /
PLUCK / BELL / BASS / OTHER, feedback, output levels. The scoring is conservative
guidance (weights calibrated by listening — see the project plan), and its unit
tests run with the host suite (`tools/test_dx7_mpe_bank.py` in `tests/run_tests.sh`).

The end-to-end flow: get the curated DX7 library (`sysexFinal.zip`, MiniDexed
discussion #456), `scan` it (a few seconds — ~36k unique voices), `make OUT.syx
<tree> --top 32 --fill` for a **category-balanced** bank (a plain greedy top
collapses to EP ties on the EP-heavy corpus), then **drop the bank on the browser
emulator** above — or flash it to the FM-1 later via the web editor's FM6 tab.

## Voice budget

`NVOICE` (8 by default) is a build-time override: `NVOICE=12 ./build.sh` (or 16) raises the shared voice pool.
Rendering the higher voice counts across the FM-1's two cores is a separate work item (see the project plan).

## Building and installing

Building needs the JieLi pi32v2 toolchain and the AC79 SDK — see [BUILDING.md](BUILDING.md). On macOS the
Linux-only toolchain runs in a Docker container; the project's `BUILD-NOTES.md` documents the environment
quirks (`DOCKER_CONFIG`, a venv for `Pillow`/`fontTools`).

Install a built package over USB:

```sh
python3 tools/fm1_install.py build/felucca.fwsc
```

or through a web installer in Chrome/Edge. Note: **upstream Felucca's installer and editor serve that
project's own releases** — use them only to return to stock Felucca; for this fork, build and flash from
source (or a release here).

If an install fails and the FM-1 no longer starts, recovery needs
[FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter).

## Upstream, credits and licence

Fork of **Felucca 1.6.1 by Leo Kuroshita (@kurogedelic), Hügelton Instruments**
([upstream](https://github.com/hugelton/Felucca) · [wiki](https://github.com/hugelton/Felucca/wiki/Home)).
Free software: [GPL-3.0-only](LICENSE); the Hügelton Sample Pack is CC0 1.0; the engines in `firmware/engines`
are MIT ([Felucca-Engines](https://github.com/hugelton/Felucca-Engines)); the bundled fonts and ported DSP keep
their own licences ([LICENSES/](LICENSES/), [LICENSING.md](LICENSING.md)). Thanks to everyone whose work is in
it: [CREDITS.md](CREDITS.md). The MPE additions are the fork authors' work, GPL-3.0 like the rest.

AI-assisted development: like upstream, this fork is developed with the assistance of AI coding agents; no
generative AI is used for music, icons or artwork.

M-VAVE and FM-1 are trademarks of their respective owners. This firmware is not affiliated with or endorsed by them.

Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments; MPE additions © 2026 the fork authors.