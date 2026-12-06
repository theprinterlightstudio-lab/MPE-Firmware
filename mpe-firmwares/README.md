# MPE Firmwares for the M-VAVE FM-1

MPE-enabled firmware adaptations for the M-VAVE FM-1, intended for use with MPE controllers such as the ROLI Seaboard.

**Date:** 28 November 2026

## Copyright, Ownership and Attribution

Each firmware included in this collection remains the intellectual property of its respective original developer or copyright holder. All original copyrights, licenses, and ownership rights remain with their respective owners.

This collection contains forks and adaptations created by **Arbi Barbarona** specifically to provide MPE-enabled firmware versions for use with the M-VAVE FM-1. The purpose of this work is to extend compatibility with MPE controllers and make expressive MPE performance possible on the FM-1.

The original firmware projects are not claimed as my own work. My contributions are limited to the modifications, MPE adaptations, integration, and related features that I have personally developed.

Please credit the original developer when using or redistributing any firmware. Refer to the original project and its license for applicable permissions and redistribution conditions.

### Original Developers and Sources

- **ARBI MPE 1:** Original firmware and MPE adaptation by Arbi Barbarona.
- **h1-MPE:** Original developer: [jakehandy]. Original project: [https://github.com/jakehandy/h1].
- **JIANT-MPE:** Original developer: [juanjiant-bit]. Original project: [https://github.com/juanjiant-bit/JIANT].
- **FMini-1-MPE:** Original developer: [ruppert]. Original project: [https://github.com/ruppert/fmini-1].
- **OberVave-MPE:** Original developer: [zvenson69]. Original project: [https://github.com/zvenson/obervave/releases].
- **InfeKt-MPE:** Original developer: [ J0KERPACK]. Original project: [https://j0kerpack.github.io/InfeKt-FM1/].

---

## Installation and MPE Setup

Flash one firmware at a time.

**Seaboard settings:**
- Enable MPE mode.
- Set pitch bend range to 48 semitones.

### Available Firmwares

**ARBI-MPE-1.fwsc — ARBI MPE 1 (original work)**

- MENU > MIDI > MIDI IN = MPE.
- Key velocity starts OFF (GLO > KEYS).
- MPE 2ND (MENU > MIDI, T3 row in MPE mode): OFF / LAY T1-4 / SPL T1-4.
- SPLIT AT on the T4 row.
- MENU > STYLE > BANNER: red title bands, big text, live MPE finger panel on HOME.

**h1-MPE.fwsc**

- BEND setting → MPE.
- Gestures are recorded into the loop and saved with it.

**JIANT-MPE.fwsc**

- MIDI route → MPE.
- Gestures recorded in the sequencer; kept in the autosave only (they come back after a power cycle, not per saved project).

**FMini-1-MPE.fwsc**

- PITCH BEND → MPE.
- Gestures recorded in the sequencer; saved with each project and the autosave.

**OberVave-MPE.fwsc**

- MIDI channel → MPE.
- Gestures recorded in the sequencer; saved with each pattern slot.

**InfeKt-MPE.fwsc**

- GLOBAL > MIDI > A CHANNEL > IN → MPE (after 16).
- Live play only, no gesture recording.
- Per-note bend ±48; pressure = matrix PRESSURE, slide (CC74) = matrix CC 1, per voice.
- The drum channel is ignored in MPE.
- Factory banks and wavetables are not in the firmware: load them from infekt-fm1.html (Patches / Wavetables tabs), not the Installation tab.

## Compatibility

Every firmware still works as before when MPE is not selected.

## FM Buddy Big Screen Support

Every firmware here sends its screen to FM Buddy over USB.

- ARBI-MPE-1, JIANT, FMini-1, h1, InfeKt: Big Screen protocol 2 (the same code as ARBI MPE 1).
- OberVave: its own built-in FM-1 Mirror (protocol 1), which FM Buddy also reads.
- InfeKt's memory is full, so its version has no buffer: a busy screen may redraw itself on FM Buddy now and then.

---

**Credits and thanks:** Respect and appreciation to all original firmware developers whose work made these MPE adaptations possible.

---

## Files here

- `MPE FMini-1.fwsc`, `MPE JIANT.fwsc`, `MPE OberVave.fwsc`, `MPE InfeKt.fwsc`, `MPE h1.fwsc`: the MPE builds, flash one at a time (the ARBI MPE 1 installer, or the original project's own updater).
- `virtual/`: Virtual devices (in the browser) of FMini-1, JIANT and OberVave built from their MPE sources, and InfeKt's own emulator (its stock firmware inside). h1 has no emulator.
- `PLAY-VIRTUAL-FIRMWARES.bat`: serves `virtual/` on http://127.0.0.1:8793 (WSL) and opens a chooser.

## Virtual devices and the Stream Deck

Each Virtual device has the ARBI MPE 1 Stream Deck bridge inside (`tools/streamdeck/bridge/sdbridge.js`), so the
Stream Deck plugin (`tools/streamdeck`) plays it: buttons, knobs, keys, MASTER, the LEDs and the screen; JIANT also
shows its four knob values on the dial strips.
