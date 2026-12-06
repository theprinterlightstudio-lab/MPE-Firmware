// SPDX-License-Identifier: GPL-3.0-only
// ARBI MPE 1 Stream Deck plugin: DIRECT mode, the FM-1 itself over USB MIDI (no browser). The FM-1's PANEL link
// (firmware/src/editor_panel.c, SysEx F0 7D 46 4C 54 ..):
//   84 01 02   keep-alive, every second, asking for the face (op 7)      84 00   stream off
//   84 03 b0 b1 k0..k3 e0..e6   our buttons / keys held (by label / key), knob detents (+64): pressed on the FM-1
//   84 07 ...  the face: LEDs, the selected track, its sound (engine, category, user slot, name), the four knob cards
// Windows lets one program at a time use a MIDI port: while this is on, the web page, the editor, FM Buddy and a DAW
// cannot open the FM-1. MASTER is the FM-1's own pot: it cannot be turned from here.
import { createRequire } from "module";

const HDR = [0xf0, 0x7d, 0x46, 0x4c, 0x54];
const CAT = ["-", "BASS", "LEAD", "PAD", "PLUCK", "KEYS", "DRUM", "FX", "OTHER"];

export function createDirect({ log, onFace, onState, onRaw }) {
  let midi = null, inp = null, out = null, timer = null, port = "", want = false, match = "", lastSeen = 0, hasFace = false, openedAt = 0, miss = 0, lastPort = "", flags = 2;   // flags: keep-alive 84 01 xx: 2 = the face, | 1 = state sections (a page follows)
  const held = { b: 0, k: 0 };
  // alive: it answered in the last 5 s (op 1 to each keep-alive). connecting: just opened, no answer yet (3 s).
  // miss: opens that found no port in a row (NOT FOUND only after 3: Windows re-lists ports for a moment now and then)
  const st = () => {
    const now = Date.now(), alive = !!out && lastSeen > 0 && now - lastSeen < 5000;
    return { want, open: !!out, alive, connecting: !!out && !alive && now - openedAt < 3000, face: hasFace, port: port || lastPort, miss };
  };
  const tell = () => onState(st());

  function lib() {
    if (midi) return midi;
    try { midi = createRequire(import.meta.url)("@julusian/midi"); } catch (e) { log(`MIDI library: ${e.message}`); midi = null; }
    return midi;
  }
  // a port's name without the number Windows (RtMidi) puts after it ("ARBI MPE 1 1"): the same for in and out
  const base = (n) => n.replace(/\s+\d+$/, "").trim().toLowerCase();
  function find(io) {                                     // the port picked (else the FM-1's: "ARBI MPE 1", not virtual)
    const want = (match || "").trim().toLowerCase(), n = io.getPortCount(), names = [];
    for (let i = 0; i < n; i++) names.push(io.getPortName(i));
    if (want) {                                           // picked from the list (or typed): exact, then same base, then part
      let i = names.findIndex((x) => x.toLowerCase() === want);
      if (i < 0) i = names.findIndex((x) => base(x) === base(want));
      if (i < 0) i = names.findIndex((x) => x.toLowerCase().includes(want));
      return i < 0 ? null : { i, name: names[i] };
    }
    for (let i = 0; i < n; i++) {
      const l = names[i].toLowerCase();
      if (!l.includes("virtual") && (l.includes("arbi mpe") || l.includes("felucca"))) return { i, name: names[i] };
    }
    return null;
  }
  function frame(body) { return [...HDR, ...body, 0xf7]; }
  function tx(body) { try { out && out.sendMessage(frame(body)); } catch (e) { log(`send: ${e.message}`); close(); } }
  function panel(enc) {                                     // op 3: what we hold now, and knob detents
    const e = [0, 0, 0, 0, 0, 0, 0].map((_, i) => 64 + Math.max(-63, Math.min(63, (enc && enc[i]) || 0)));
    const b = held.b, k = held.k;
    tx([3, b & 127, (b >> 7) & 127, k & 127, (k >> 7) & 127, (k >> 14) & 127, (k >> 21) & 127, ...e]);
  }
  function open() {
    const m = lib();
    if (!m) return false;
    try {
      const i = new m.Input(), o = new m.Output(), pi = find(i), po = find(o);
      if (!pi || !po) { try { i.closePort(); o.closePort(); } catch {} miss++; return false; }
      i.ignoreTypes(false, true, true);                     // SysEx in; no clock, no active sensing
      i.on("message", (_dt, msg) => take(msg));
      i.openPort(pi.i);
      o.openPort(po.i);
      inp = i; out = o; port = lastPort = po.name; lastSeen = 0; hasFace = false; openedAt = Date.now(); miss = 0;
      log(`FM-1 direct: ${po.name}`);
      tx([1, flags]);
      tell();
      return true;
    } catch (e) {
      log(`FM-1 direct: ${e.message} (another program may have the port: close the page / FM Buddy / the DAW)`);
      miss++;
      close();
      return false;
    }
  }
  function close() {
    try { if (out) out.sendMessage(frame([0])); } catch {}
    try { if (inp) { inp.removeAllListeners?.("message"); inp.closePort(); } } catch {}
    try { out && out.closePort(); } catch {}
    inp = out = null; port = ""; held.b = held.k = 0;
    tell();
  }
  function tick() {                                         // each second: keep the link, or look for the FM-1 again
    if (!want) return;
    if (!out) { open(); tell(); return; }                    // look again every second
    tx([1, flags]);
    const quiet = Date.now() - (lastSeen || openedAt);       // no answer for 10 s (or never): open the port again
    if (quiet > 10000) { log("FM-1 direct: no answer for 10 s, reopening"); lastSeen = 0; close(); open(); }
    tell();
  }
  const txt = (a, o, n) => { let s = ""; for (let i = 0; i < n && a[o + i]; i++) s += String.fromCharCode(a[o + i]); return s; };
  const r7 = (a, o, n) => { let v = 0; for (let i = 0; i < n; i++) v |= (a[o + i] & 127) << (7 * i); return v >>> 0; };
  function take(msg) {
    if (msg.length < 7 || msg[0] !== 0xf0 || msg[1] !== 0x7d || msg[2] !== 0x46 || msg[3] !== 0x4c) return;
    if (onRaw) onRaw(Array.from(msg));                      // (all of the FM-1's frames: the page that follows it)
    if (msg.length < 8 || msg[4] !== 0x54) return;
    const was = !lastSeen || Date.now() - lastSeen >= 5000;
    lastSeen = Date.now();                                  // (any answer of the link: op 1 to our keep-alive, 2, 7)
    if (was) tell();
    if (msg[5] !== 7) return;
    const a = msg.slice(6, msg.length - 1);
    if (a.length < 13 + 5 + 16 + 8 + 4 * 29) return;
    const face = {
      leds: [r7(a, 0, 3), r7(a, 3, 4), r7(a, 7, 2), r7(a, 9, 4)],
      sel: a[13], eng: a[14], cat: CAT[a[15] % CAT.length] || "-", user: a[16], playing: !!a[17],
      name: txt(a, 18, 16), engine: txt(a, 34, 8), cards: [],
    };
    for (let c = 0, o = 42; c < 4; c++, o += 29) {
      const r = r7(a, o + 26, 2);
      face.cards.push({ label: txt(a, o, 10), val: txt(a, o + 10, 10), unit: txt(a, o + 20, 6), ratio: r ? r - 1 : -1, dim: a[o + 28] });
    }
    if (!hasFace) { hasFace = true; tell(); }
    onFace(face);
  }
  timer = setInterval(tick, 1000);
  return {
    set(on, m) {                                            // switch direct mode on / off (m: the port name's part, "" = auto)
      const moved = (m || "") !== match;
      match = m || "";
      if (on === want) { if (on && (moved || !out)) { if (out) close(); open(); } return; }
      want = on;
      if (on) { miss = 0; open(); } else close();
      tell();
    },
    get on() { return want; },
    follow(on) { const f = on ? 3 : 2; if (f !== flags) { flags = f; if (out) tx([1, flags]); } },   // a page wants the state too
    raw(d) {                                                // a page's own frames to the FM-1 (op 3, 6, backup 65-67); not
      if (!out || !Array.isArray(d) || d.length < 6 || d[0] !== 0xf0 || d[d.length - 1] !== 0xf7) return;   //  its keep-alive
      if (d.length > 8192 || d.some((x) => !Number.isInteger(x) || x < 0 || x > 255)) return;
      if (d[4] === 0x54 && (d[5] === 0 || d[5] === 1)) return;
      try { out.sendMessage(d); } catch (e) { log(`send: ${e.message}`); close(); }
    },
    state: st,
    input(m) {                                              // the Stream Deck's {t:"btn"|"key"|"enc"|"master"}
      if (!want || !out) return;
      if (m.t === "btn" && m.b >= 0 && m.b < 14) { held.b = m.down ? held.b | (1 << m.b) : held.b & ~(1 << m.b); panel(); }
      else if (m.t === "key" && m.k >= 0 && m.k < 27) { held.k = m.down ? (held.k | (1 << m.k)) >>> 0 : (held.k & ~(1 << m.k)) >>> 0; panel(); }
      else if (m.t === "enc" && m.role >= 0 && m.role < 7) { const e = []; e[m.role] = m.n | 0; panel(e); }
      // (master: the FM-1's pot, not remote)
    },
    ports() {                                               // the MIDI ports both ways (outputs, by name), for the picker
      const m = lib(); if (!m) return { out: [], in: [], error: "the MIDI library did not load" };
      try {
        const o = new m.Output(), i = new m.Input(), list = (io) => Array.from({ length: io.getPortCount() }, (_, k) => io.getPortName(k));
        const r = { out: list(o), in: list(i) };
        try { o.closePort(); i.closePort(); } catch {}
        return r;
      } catch (e) { return { out: [], in: [], error: e.message }; }
    },
    stop() { clearInterval(timer); close(); },
  };
}
