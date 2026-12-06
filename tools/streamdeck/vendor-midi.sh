#!/bin/sh
# ARBI MPE 1 Stream Deck plugin: put the MIDI library (DIRECT mode, src/fm1direct.js) beside bin/plugin.js.
# esbuild leaves @julusian/midi out of the bundle (a native addon); this copies it, its two helpers and only the
# Windows x64 / Mac prebuilt binaries into com.arbi.virtualmpe.sdPlugin/bin/node_modules. Run after npm install.
set -e
cd "$(dirname "$0")"
B=com.arbi.virtualmpe.sdPlugin/bin/node_modules
mkdir -p "$B/@julusian/midi/prebuilds"
M=node_modules/@julusian/midi
cp -r "$M/dist" "$M/package.json" "$M/load-native.js" "$M/binding-options.js" "$M/LICENSE" "$B/@julusian/midi/"
for p in win32-x64 win32-arm64 darwin-x64 darwin-arm64; do cp -r "$M/prebuilds/midi-$p" "$B/@julusian/midi/prebuilds/"; done
cp -r node_modules/pkg-prebuilds node_modules/tslib "$B/"
rm -f "$B/@julusian/midi/dist/"*.map "$B/@julusian/midi/dist/"*.d.ts
echo "vendor-midi: $(du -sh "$B" | cut -f1) in $B"
