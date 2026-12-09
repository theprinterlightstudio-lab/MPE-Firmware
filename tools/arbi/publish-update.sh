#!/bin/bash
# ARBI MPE 1: build the FM-1 firmware (USB Host on), rebuild the Virtual Arbi MPE, regenerate the web suite (site/:
# installer, editor, sound designer, sequencer, virtual) and commit it all. Pushing is done from PowerShell after.
#   wsl -d Ubuntu-22.04 --cd "G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator" -- bash tools/arbi/publish-update.sh
cd "$(dirname "$0")/../.." || exit 1
export JIELI_TOOLCHAIN=/home/arbib/.jieli/toolchain AC79_SDK=/mnt/c/Users/arbib/fw-AC79_AIoT_SDK_V1.2.1 FELUCCA_USB_HOST=1
echo "1/4 FM-1 firmware (a few minutes; SKIP_FW=1 keeps the last build)"
if [ "${SKIP_FW:-0}" = 1 ]; then B=0; else python3 tools/build.py > build/pub_build.log 2>&1; B=$?; fi
grep -iE "overflow|image" build/pub_build.log | tail -3
[ $B -eq 0 ] && [ -f build/ARBI-MPE-1.fwsc ] || { echo "FIRMWARE BUILD FAILED - nothing committed"; tail -15 build/pub_build.log; exit 1; }
echo "2/4 Virtual Arbi MPE"
[ -f "$HOME/emsdk/emsdk_env.sh" ] && . "$HOME/emsdk/emsdk_env.sh" >/dev/null 2>&1
sh web/emu/build.sh > build/pub_emu.log 2>&1 || { echo "VIRTUAL BUILD FAILED - nothing committed"; tail -15 build/pub_emu.log; exit 1; }
echo "3/4 web suite (site/)"
python3 web/make_suite.py build/ARBI-MPE-1.fwsc site | tail -2 || exit 1
echo "4/4 commit"
git add NOTICE firmware tests web site tools/build.py tools/gen_samples.py tools/gen_splash.py tools/level_presets.py \
    tools/sloop_presets.py tools/streamdeck tools/arbi/publish-update.sh
git reset -q firmware/src/usb_host_api.h 2>/dev/null
git commit -q -F - <<'MSG' && git log --oneline -1
ARBI MPE 1: USB Host, SLOOP 2.8.5 sounds, audio fixes, SMK-37 on host, Stream Deck 1.9, web suite update

- USB Host (FELUCCA_USB_HOST=1, GLO > MIDI IN = HOST): Melodee host port (MPL-2.0, see NOTICE); a keyboard on the
  host port follows the FM-1's OCT; in MPE mode its master-channel notes go to the first member channel
- SLOOP 2.8.5 factory sounds on the shared engines (M1, E2, VOICE, DRUM, FM6, SAMPLE kept), per-sound loudness
  trim to -20 LUFS, PHYS gain as SLOOP 2.5
- audio: limiter no longer clips chords (int32 lookahead), SLOOP #4 rounded gains (less hiss), VDC14/SYSVDD at boot
- mod wheel = vibrato on sounds with no MODW matrix slot
- SEQ > TRACKS: no footer, taller rows; splash palette merge and shorter piano sample to fit XIP
- Stream Deck plugin 1.9: presses go to the page when the FM-1 USB link is on but the FM-1 is not connected
- site/: installer firmware, sound designer, sequencer and Virtual Arbi MPE regenerated

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_013Uc9hF4reza2Wp1oFyXCAF
MSG
git status --short | head -20
