// SPDX-License-Identifier: GPL-3.0-only
const FM6_BANK = 4096;                  // a 32-voice FM6/DX7 bank (web_fm6_bank_src/load, felucca_web.c)
// Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
// Felucca in an AudioWorklet: felucca.wasm is the whole FM-1 firmware against a simulated FM-1
// (web/emu/felucca_web.c). Each render quantum asks it for 128 frames, which runs the device's clock forward;
// between quanta the page's input goes in and, about 30 times a second (4 when the page is hidden), the screen,
// the lights and any changed flash go out. After X0X's web/emu/worklet.js (charlesvestal/fm1-x0x, GPL-3.0).

// The flash the page keeps: storage.c's areas (projects, user presets and their FM6 patches, the user sample
// slots 0x97000..0xDFFFF; the autosave 0xE5000..0xE6FFF (1.2) and FM6's voice bank 0xE7000 (1.4.1); the settings and
// the second FM6 copy 0xFC000..0xFFFFF), only the sectors that hold something (an erased sector is all 0xFF). {offset: bytes}
export const STORE_AREAS = [[0x97000, 0xE0000], [0xE5000, 0xE8000], [0xFC000, 0x100000]];
export function storeSectors(nor) {
  const out = {};
  for (const [a, b] of STORE_AREAS)
    for (let off = a; off < b; off += 4096) {
      const s = nor.subarray(off, off + 4096);
      if (s.some((v) => v !== 0xFF)) out[off] = s.slice();
    }
  return out;
}
export function restoreSectors(nor, sectors) {
  for (const [k, v] of Object.entries(sectors || {})) {
    const off = +k, b = v instanceof Uint8Array ? v : new Uint8Array(v);
    if (STORE_AREAS.some(([a, e]) => off >= a && off + 4096 <= e && off % 4096 === 0) && b.length === 4096)
      nor.set(b, off);
  }
}

export const HOLD_MS = 24;

// The panel's knobs from a MIDI controller (the page's Web MIDI in): CC 20..26 turn SELECT, ALGORITHM, PRESETS,
// KNOB 1..4 (the encoder roles), a detent a step; CC 27 sets MASTER (a pot on the FM-1: absolute in every mode). The
// firmware's CC map (midi_control.c) has none of them, so they stay here. mode, as the controller sends a turn:
//   abs  absolute (the default): by how far the value moves, so it takes over from anywhere without a jump; last:
//        the value each knob CC sent before (the first one only takes its place)
//   bin  relative, 64 +- n (65 = +1, 63 = -1)
//   twos relative, two's complement (1 = +1, 127 = -1)
//   sign relative, sign bit (1 = +1, 65 = -1)
// -> {role, n} | {master: 0..1023} | null (not one of them: on to the firmware)
export const KNOB_CC = 20, MASTER_CC = 27, KNOB_MODES = ["abs", "bin", "twos", "sign"];
export function midiKnob(last, cc, value, mode = "abs") {
  if (cc === MASTER_CC) return { master: Math.round(value * 1023 / 127) };
  const role = cc - KNOB_CC;
  if (role < 0 || role >= 7) return null;
  if (mode === "bin") return { role, n: value - 64 };
  if (mode === "twos") return { role, n: value < 64 ? value : value - 128 };
  if (mode === "sign") return { role, n: value < 64 ? value : 64 - value };
  const was = last[role];
  last[role] = value;
  return { role, n: was === undefined ? 0 : value - was };
}

if (typeof registerProcessor === "function") {
  const clock = globalThis.performance ? () => globalThis.performance.now() : () => Date.now();
  class Felucca extends AudioWorkletProcessor {
    constructor() {
      super();
      this.ex = null;
      this.sentDraws = -1;
      this.sentWrites = -1;
      this.sentCards = -1;
      this.sentLeds = "";
      this.lastFrame = 0;
      this.period = 1 / 30;
      this.busy = 0;
      this.frames = 0;
      this.queue = [];                                // button / key changes, each held >= HOLD_MS of device time
      this.nextOk = 0;
      this.port.onmessage = (e) => this.onMessage(e.data);
    }

    async onMessage(m) {
      if (m.type === "load") {
        try {
          const { instance } = await WebAssembly.instantiate(m.wasm, {});
          const ex = instance.exports;
          ex._initialize();
          ex.web_nor_erase();
          restoreSectors(new Uint8Array(ex.memory.buffer, ex.web_nor(), ex.web_nor_size()), m.sectors);
          ex.web_master(m.master ?? 700);
          ex.web_boot();
          this.ex = ex;
          this.sentWrites = ex.web_flash_writes_count();
          this.port.postMessage({ type: "ready", rate: ex.web_sample_rate() });
        } catch (err) {
          this.port.postMessage({ type: "error", message: String(err && err.message || err) });
        }
        return;
      }
      const ex = this.ex;
      if (!ex) return;
      if (m.type === "buttons" || m.type === "keys") this.queue.push(m);
      else if (m.type === "enc") ex.web_enc(m.role, m.n | 0);
      else if (m.type === "master") ex.web_master(m.value | 0);
      else if (m.type === "midi") ex.web_midi(m.data[0] | 0, m.data[1] | 0, m.data[2] | 0);
      else if (m.type === "fm6bank") {
        const mem = ex.memory.buffer;
        const src = new Uint8Array(mem, ex.web_fm6_bank_src(), FM6_BANK);
        src.set(m.bank);
        const nm = new Uint8Array(mem, ex.web_fm6_bank_name(), 12);
        const name = String(m.name || "LOADED").slice(0, 10).toUpperCase();
        for (let i = 0; i < 12; i++) nm[i] = i < name.length ? name.charCodeAt(i) : 32;
        const rc = ex.web_fm6_bank_load();
        this.port.postMessage({ type: "fm6bank", rc });
      }
      else if (m.type === "sysex" && ex.web_sysex) {     // ARBI MPE 1: the web suite's SysEx (virtual FM-1, felucca_web.c)
        const b = m.data instanceof Uint8Array ? m.data : new Uint8Array(m.data);
        for (let i = 0; i < b.length; i += 60000) {
          const part = b.subarray(i, i + 60000);
          new Uint8Array(ex.memory.buffer, ex.web_sysex_in(), part.length).set(part);
          ex.web_sysex(part.length);
        }
        this.sysexOut();
      }
      else if (m.type === "visible") this.period = m.on ? 1 / 30 : 1 / 4;
      else if (m.type === "vis") { this.vis = Array.isArray(m.modes) ? m.modes.filter((x) => x >= 0 && x < 6).slice(0, 6) : []; this.visT = 0; }   // (Stream Deck VISUALIZER dials)
      else if (m.type === "strip") { this.wantStrip = !!m.on; this.sentStrip = -1; }   // (a Stream Deck is there)
    }

    sysexOut() {                                      // the device's SysEx out (replies, pushes) to the page
      const ex = this.ex;
      if (!ex.web_sysex_out) return;
      const n = ex.web_sysex_out();
      if (n) this.port.postMessage({ type: "sysex", data: new Uint8Array(ex.memory.buffer, ex.web_sysex_out_buf(), n).slice() });
    }

    publish() {
      const ex = this.ex, mem = ex.memory.buffer;
      const msg = { type: "frame" };
      const leds = [ex.web_lit_buttons(), ex.web_lit_keys(), ex.web_dim_buttons(), ex.web_dim_keys(), ex.web_dim_level(),
                    ex.web_breath_buttons(), ex.web_breath_keys(), ex.web_mid_keys ? ex.web_mid_keys() : 0];
      const an = ex.web_anim_levels ? ex.web_anim_levels() : 0;   // the power-on sweep: each LED's level
      const anim = an ? Array.from(new Uint8Array(mem, an, 41)) : null;
      const key = leds.join(",") + (anim ? ";" + anim.join(",") : "");
      if (key !== this.sentLeds) {
        this.sentLeds = key;
        msg.leds = leds;
        msg.anim = anim;
      }
      if (this.frames >= 44100) {                     // the share of real time spent running the device
        msg.load = this.busy / (this.frames / 44.1);
        this.busy = this.frames = 0;
      }
      if (ex.web_cards && ex.web_cards_gen() !== this.sentCards) {   // ARBI MPE 1: the four knob cards (Stream Deck dials)
        this.sentCards = ex.web_cards_gen();
        const b = new Uint8Array(mem, ex.web_cards(), 4 * 56), dv = new DataView(mem, ex.web_cards(), 4 * 56);
        const str = (o, n) => { let t = ""; for (let i = 0; i < n && b[o + i]; i++) t += String.fromCharCode(b[o + i]); return t; };
        msg.cards = [0, 1, 2, 3].map((c) => ({ label: str(c * 56, 16), val: str(c * 56 + 16, 16), unit: str(c * 56 + 32, 12),
                                               ratio: dv.getInt32(c * 56 + 44, true), dim: dv.getInt32(c * 56 + 48, true) }));
      }
      if (ex.web_sound_name) {                        // ARBI MPE 1: the sound's name (the Stream Deck PRESETS dial)
        const nb = new Uint8Array(mem, ex.web_sound_name(), 16);
        let pn = ""; for (let i = 0; i < 16 && nb[i]; i++) pn += String.fromCharCode(nb[i]);
        if (pn !== this.sentName) { this.sentName = pn; msg.pname = pn; }
      }
      const transfer = [];
      if (ex.web_strip_draw && this.wantStrip) {      // ARBI MPE 1: the Stream Deck PRESET dial strip (200 x 100)
        const g = ex.web_strip_draw();
        if (g !== this.sentStrip) {
          this.sentStrip = g;
          msg.strip = new Uint16Array(mem, ex.web_strip_px(), 200 * 100).slice();
          transfer.push(msg.strip.buffer);
        }
      }
      if (ex.web_vis_draw && this.vis && this.vis.length && currentTime - (this.visT || 0) >= 0.1) {   // ARBI: VISUALIZER strips, 10 a second
        this.visT = currentTime;
        msg.vis = this.vis.map((mode) => {
          const px = new Uint16Array(ex.memory.buffer, ex.web_vis_draw(mode), 240 * 120).slice();
          transfer.push(px.buffer);
          return { mode, px };
        });
      }
      const draws = ex.web_screen_draws();
      if (draws !== this.sentDraws) {
        this.sentDraws = draws;
        msg.fb = new Uint16Array(mem, ex.web_screen(), 240 * 240).slice();
        transfer.push(msg.fb.buffer);
      }
      const writes = ex.web_flash_writes_count();
      if (writes !== this.sentWrites) {               // a save is done within one main-loop pass: whole here
        this.sentWrites = writes;
        msg.sectors = storeSectors(new Uint8Array(mem, ex.web_nor(), ex.web_nor_size()));
      }
      if (msg.leds || msg.fb || msg.sectors || msg.cards || msg.strip || msg.vis || msg.pname !== undefined || msg.load !== undefined) this.port.postMessage(msg, transfer);
    }

    // A click's down and up can arrive within one render quantum, but the FM-1's contacts never close for less than
    // its debounce, and the UI reads them once a frame: each change of the buttons or the keys stays HOLD_MS of the
    // device's time before the next one goes in (a tap: down for a frame and more, then up).
    input() {
      const ex = this.ex, now = ex.web_now_ms();
      while (this.queue.length && now - this.nextOk >= 0) {
        const m = this.queue.shift();
        if (m.type === "buttons") ex.web_buttons(m.mask >>> 0);
        else ex.web_keys(m.mask >>> 0);
        this.nextOk = now + HOLD_MS;
      }
    }

    process(inputs, outputs) {
      const ex = this.ex;
      if (!ex) return true;
      if (this.queue.length) this.input();
      const out = outputs[0], n = out[0].length;
      const t0 = clock();
      ex.web_render(n);
      this.sysexOut();
      this.busy += clock() - t0;
      this.frames += n;
      out[0].set(new Float32Array(ex.memory.buffer, ex.web_out_l(), n));
      if (out[1]) out[1].set(new Float32Array(ex.memory.buffer, ex.web_out_r(), n));
      if (currentTime - this.lastFrame >= this.period) {
        this.lastFrame = currentTime;
        this.publish();
      }
      return true;
    }
  }
  registerProcessor("felucca", Felucca);
}
