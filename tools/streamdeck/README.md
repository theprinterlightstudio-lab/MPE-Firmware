# Virtual Arbi MPE — Stream Deck plugin

Plays the Virtual Arbi MPE (web/emu, the FM-1 emulator page) from a Stream Deck + / + XL, and through it a
linked FM-1 running ARBI MPE 1. It acts at the emulator's hardware layer (buttons, knobs, keys), so it plays
whatever firmware runs in the Virtual device.

## Install
Double-click `dist/com.arbi.virtualmpe.streamDeckPlugin` (Stream Deck 7.1 or newer). The actions appear under
**Virtual Arbi MPE**. Then open the Virtual Arbi MPE page (ARBI-TESTER.bat, http://localhost:8791/virtual/) and
press Switch on: it connects to the plugin by itself (ws://127.0.0.1:8792).

## Actions
- **Button**: one of FX SCL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+, lit as its LED. Behaviour: as the
  real button (tap, hold, combos by holding two keys) or latch. "Held with": a second button (REC + HOME = PANIC).
- **Knob** (dial): KNOB 1..4, PRESETS, SELECT, ALGORITHM or MASTER. The strip draws the firmware's BANNER knob with the
  card's label and value. Push / touch: a button of your choice.
- **Knob step** (key): a knob a detent left or right (hold repeats), e.g. ALGORITHM or MASTER.
- **Keybed key**: one of the 27 rubber keys F3..G5, lit as its slit.
- **Screen**: the Virtual screen, small.

## Suggested Stream Deck + XL layout (36 keys, 6 dials)
Dials: KNOB 1, KNOB 2, KNOB 3, KNOB 4, PRESETS, SELECT.
Row 1: FX SCL ENV LFO EDIT GLO · Screen · ◀ ALGORITHM ▶ ALGORITHM
Row 2: HOME SAVE ARP SEQ PLAY REC · OCT- OCT+ · PANIC (REC + HOME)
Rows 3-4: Keybed keys F3..G5 (27), or a folder with them.

## Build
    npm install
    npm run build      # src/plugin.js -> com.arbi.virtualmpe.sdPlugin/bin/plugin.js
    npm run pack       # dist/com.arbi.virtualmpe.streamDeckPlugin
