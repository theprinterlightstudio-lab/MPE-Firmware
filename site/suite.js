// SPDX-License-Identifier: GPL-3.0-only
// ARBI MPE 1 web suite: the bar on top of every page (HOME, INSTALL, EDITOR, SOUND, SEQUENCER, VIRTUAL ARBI MPE) and the
// VIRTUAL ARBI MPE switch. Load it in <head> as a plain script, before the page's own: <script src="suite.js"></script>
// (a page one folder down: data-base="../").
//
// VIRTUAL ARBI MPE ON: the page's Web MIDI is replaced by one port, "ARBI MPE 1 (virtual)". Its SysEx goes over
// a BroadcastChannel to the Virtual Arbi MPE page (virtual/index.html: the firmware itself, compiled to WebAssembly,
// with its editor handler), which must be open in another tab of the same site. The installer gets a virtual Arbi MPE
// of its own (the update protocol: the running firmware, its loader, the reboot), which checks every byte it reads.
// Switched with the bar's button, ?virtual=1 / ?virtual=0, kept in localStorage.
(() => {
  "use strict";
  const me = document.currentScript;
  const base = (me && me.dataset.base) || "";
  const page = (me && me.dataset.page) || (location.pathname.split("/").pop() || "index.html").replace(/\.html$/, "") || "index";
  const KEY = "arbi-vfm1";
  const qs = new URLSearchParams(location.search);
  if (qs.has("virtual")) { try { localStorage.setItem(KEY, qs.get("virtual") === "1" ? "1" : "0"); } catch (e) {} }
  let on = false;
  try { on = localStorage.getItem(KEY) === "1"; } catch (e) {}
  if (page === "virtual") on = false;               // the Virtual Arbi MPE page itself uses real MIDI (the Seaboard)

  const NAME = "ARBI MPE 1 (virtual)";
  const chan = "BroadcastChannel" in window ? new BroadcastChannel("arbi-vfm1") : null;
  const me_id = Math.random().toString(36).slice(2);
  let alive = false, lastPong = 0;

  /* ---------------------------------------------------------- the virtual port pair --- */
  function frames(bytes) {                         // F0 .. F7 frames (the Virtual Arbi MPE sends them back to back)
    const out = [];
    let s = -1;
    for (let i = 0; i < bytes.length; i++) {
      if (bytes[i] === 0xF0) s = i;
      else if (bytes[i] === 0xF7 && s >= 0) { out.push(bytes.slice(s, i + 1)); s = -1; }
    }
    return out;
  }
  const input = { id: "arbi-vfm1-in", name: NAME, manufacturer: "ARBI", type: "input", state: "connected",
    connection: "open", onmidimessage: null, open: async () => input, close: async () => input,
    _l: [], addEventListener(t, f) { if (t === "midimessage") this._l.push(f); },
    removeEventListener(t, f) { this._l = this._l.filter((x) => x !== f); } };
  const deliver = (d) => {
    const ev = { data: d, timeStamp: performance.now() };
    if (input.onmidimessage) input.onmidimessage(ev);
    input._l.forEach((f) => f(ev));
  };
  let updater = null;                              // the installer's virtual Arbi MPE (below)
  const output = { id: "arbi-vfm1-out", name: NAME, manufacturer: "ARBI", type: "output", state: "connected",
    connection: "open", open: async () => output, close: async () => output, clear() {},
    send(d) {
      const b = Uint8Array.from(d);
      if (updater) { updater.rx(Array.from(b)); return; }
      if (chan) chan.postMessage({ to: "vfm1", from: me_id, data: b });
    } };
  const access = { inputs: new Map([[input.id, input]]), outputs: new Map([[output.id, output]]), sysexEnabled: true,
    onstatechange: null, addEventListener() {}, removeEventListener() {} };
  if (chan) chan.onmessage = (e) => {
    const m = e.data || {};
    if (m.type === "pong") { alive = true; lastPong = Date.now(); paint(); return; }
    if (m.type === "bye") { alive = false; paint(); return; }
    if (m.to === "pages" && on && !updater && m.data) frames(Uint8Array.from(m.data)).forEach(deliver);
  };
  const ping = () => { if (chan) chan.postMessage({ type: "ping", from: me_id }); if (Date.now() - lastPong > 3500 && alive) { alive = false; paint(); } };

  if (on) {
    const real = navigator.requestMIDIAccess && navigator.requestMIDIAccess.bind(navigator);
    navigator.requestMIDIAccess = async () => access;
    navigator.__arbiRealMIDI = real;
  }

  /* ------------------------------------------------- the installer's virtual Arbi MPE --- */
  // The update protocol as web/test_web.mjs's FakeFM1 and the FM-1 speak it: a handshake that gives the identity,
  // the upgrade command, then the device asks for the image block by block and the page answers. The running
  // firmware reads and checks the start, says "success", reboots into its loader ("ota-FM-1_900"); the loader reads
  // the WHOLE image in 512-byte blocks, then reboots as the new firmware. Every block is compared with the image the
  // page loaded (VFM1.setImage).
  const pack7 = (data) => { const out = []; let acc = 0, nb = 0;      // as fm1ota.js: a 7-bit stream
    for (const b of data) { acc |= b << nb; nb += 8; while (nb >= 7) { out.push(acc & 0x7F); acc >>>= 7; nb -= 7; } }
    if (nb) out.push(acc & 0x7F); return out; };
  const unpack7 = (s) => { const out = []; let acc = 0, nb = 0;
    for (const b of s) { acc |= (b & 0x7F) << nb; nb += 7; while (nb >= 8) { out.push(acc & 0xFF); acc >>>= 8; nb -= 8; } }
    return out; };
  const eq = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);
  const HS = [0xF0, 0x00, 0x32, 0x45, 0x00, 0x00, 0x00, 0x40, 0x7F, 0xF7];
  const UPGRADE = [0xF0, 0x22, 0x24, 0x35, 0x7F, 0xF7];
  class VirtualUpdater {
    constructor() { this.image = null; this.identity = "FM-1_900"; this.waiting = null; this.queue = []; this.read = 0; this.bad = 0;
      this.log = []; this.onlog = null; }
    say(t) { this.log.push(t); if (this.onlog) this.onlog(t); console.info("Virtual Arbi MPE:", t); }
    reboot(identity) {
      this.identity = identity;
      this.waiting = null;
      input.state = output.state = "disconnected";
      if (access.onstatechange) access.onstatechange({ port: input });
      setTimeout(() => {
        input.state = output.state = "connected";
        input.name = output.name = identity.startsWith("ota-") ? "Felucca Update (virtual)" : NAME;
        if (access.onstatechange) access.onstatechange({ port: input });
      }, 400);
    }
    tx(bytes) { setTimeout(() => { if (input.state === "connected") deliver(Uint8Array.from(bytes)); }, 2); }
    rx(d) {
      if (eq(d, HS)) {
        const t = [...new TextEncoder().encode(this.identity)];
        this.tx([0xF0, ...pack7([0, 0x59, 0x11, 0, 0, 0, ...t, ...new Array(28 - t.length).fill(0)]), 0xF7]);
      } else if (eq(d, UPGRADE)) {
        if (!this.image) { this.say("no image to check against"); return; }
        const n = Math.ceil(this.image.length / 512);
        this.queue = this.identity.startsWith("ota-")
          ? [...Array.from({ length: n }, (_, k) => [k * 512, Math.min(512, this.image.length - k * 512)]), [0xF0000000, 8]]
          : [...Array.from({ length: 74 }, (_, k) => [k * 512, 512]), [0xE0000000, 8]];
        this.read = 0;
        this.say(this.identity.startsWith("ota-") ? `loader: reading the whole image, ${n} blocks` : "running firmware: checking the package");
        this.next();
      } else if (this.waiting) {
        const u = unpack7(d.slice(1, -1));
        const [addr, len] = this.waiting;
        const got = u.slice(14, 14 + (addr >= 0xE0000000 ? 8 : len));
        const want = addr >= 0xE0000000 ? [...new TextEncoder().encode("success"), 0] : Array.from(this.image.subarray(addr, addr + len));
        if (!eq(got, want)) { this.bad++; if (this.bad < 4) this.say(`block at 0x${addr.toString(16)}: DIFFERENT`); }
        this.waiting = null;
        this.read++;
        if (addr === 0xE0000000) { this.say("staged; rebooting into the loader"); setTimeout(() => this.reboot("ota-FM-1_900"), 300); }
        else if (addr === 0xF0000000) {
          this.say(this.bad ? `written with ${this.bad} bad blocks` : `written: ${this.read - 1} blocks of 512 B, every byte the same as the package`);
          setTimeout(() => this.reboot("FM-1_900"), 300);
        } else setTimeout(() => this.next(), 1);
      }
    }
    next() {
      const r = this.queue.shift();
      if (!r) return;
      this.waiting = r;
      const [addr, len] = r;
      const u = [0, 0x59, 0x30, 0, 0, 0, 0, addr & 0xFF, (addr >>> 8) & 0xFF, (addr >>> 16) & 0xFF, (addr >>> 24) & 0xFF, len & 0xFF, len >> 8, 0];
      let s = 0;
      for (let i = 6; i < 14; i++) s += u[i];
      u.push(~s & 0xFF);
      this.tx([0xF0, ...pack7(u), 0xF7]);
    }
  }
  if (on && page === "install") updater = new VirtualUpdater();
  window.VFM1 = { on, access, page, setImage: (img) => { if (updater) updater.image = img; }, updater,
    open: () => window.open(base + "virtual/", "arbi-vfm1") };

  /* ------------------------------------------------------------------- the bar --- */
  const css = `
  .as-bar{position:relative;z-index:50;display:flex;align-items:center;gap:6px;flex-wrap:wrap;background:#000;color:#fff;
    padding:8px 18px;border-bottom:3px solid #e0262b;font:800 15px/1.2 "Segoe UI",Inter,Arial,sans-serif;letter-spacing:.4px}
  .as-bar a{color:#fff;text-decoration:none}
  .as-logo{display:flex;align-items:center;gap:10px;font-size:19px;font-weight:900;margin-right:14px;white-space:nowrap}
  .as-dots{display:inline-flex;gap:4px}.as-dots i{width:7px;height:7px;border-radius:50%;background:#fff}.as-dots i:nth-child(3){background:#ff2a2a}
  .as-bar nav{display:flex;gap:4px;flex-wrap:wrap}
  .as-bar nav a{padding:7px 12px;border-radius:7px;color:#cfcfd6}
  .as-bar nav a:hover{background:#1e1e22;color:#fff}
  .as-bar nav a.on{background:#e0262b;color:#fff}
  .as-sp{flex:1}
  .as-gh{padding:7px 12px;border-radius:7px;color:#cfcfd6;border:2px solid #33333b;margin-right:6px}
  .as-gh:hover{border-color:#e0262b;color:#fff}
  .as-v{display:flex;align-items:center;gap:8px;background:#18181c;border:2px solid #33333b;border-radius:8px;padding:5px 10px;cursor:pointer;white-space:nowrap;color:#fff;font:inherit}
  .as-v.on{border-color:#ffd23f}
  .as-v b{color:#a2a2ad}.as-v.on b{color:#ffd23f}
  .as-led{width:10px;height:10px;border-radius:50%;background:#555}
  .as-led.ok{background:#3dff7a;box-shadow:0 0 8px #3dff7a}.as-led.wait{background:#ffd23f}
  .as-note{position:relative;z-index:50;background:#ffd23f;color:#000;font:800 15px/1.3 "Segoe UI",Inter,Arial,sans-serif;padding:8px 18px}
  .as-note a{color:#000;text-decoration:underline;cursor:pointer}
  `;
  const LINKS = [["index", "HOME", "index.html"], ["install", "INSTALL", "install.html"], ["editor", "EDITOR", "editor.html"],
    ["sound", "SOUND DESIGNER", "sound.html"], ["seq", "SEQUENCER", "seq.html"], ["virtual", "VIRTUAL ARBI MPE", "virtual/"]];
  let bar, note, led, vbtn;
  function paint() {
    if (!bar || !vbtn) return;
    vbtn.classList.toggle("on", on);
    vbtn.querySelector("b").textContent = on ? "ON" : "OFF";
    led.className = "as-led" + (on ? (page === "install" ? " ok" : alive ? " ok" : " wait") : "");
    vbtn.title = on ? (page === "install" ? "This page installs to a virtual Arbi MPE that checks every byte; nothing is sent to hardware."
      : alive ? "Talking to the Virtual Arbi MPE tab. Press to use the real FM-1 again."
      : "The Virtual Arbi MPE tab is not open: open it and switch it on.") : "Press to test this page with the Virtual Arbi MPE instead of the real one.";
    if (note) {
      note.hidden = !on || page === "virtual";
      note.innerHTML = page === "install"
        ? "VIRTUAL ARBI MPE is ON: INSTALL runs against a virtual Arbi MPE that checks every byte. Nothing goes to your real FM-1."
        : alive ? "VIRTUAL ARBI MPE is ON: this page talks to the Virtual Arbi MPE tab (the real firmware in the browser). CONNECT as usual."
        : "VIRTUAL ARBI MPE is ON but its tab is not running: <a id=\"as-open\">open the Virtual Arbi MPE</a>, press Switch on, then come back and CONNECT.";
      const a = note.querySelector("#as-open");
      if (a) a.onclick = () => window.VFM1.open();
    }
  }
  function mount() {
    const st = document.createElement("style");
    st.textContent = css;
    document.head.appendChild(st);
    bar = document.createElement("div");
    bar.className = "as-bar";
    bar.innerHTML = `<a class="as-logo" href="${base}index.html"><span class="as-dots"><i></i><i></i><i></i><i></i><i></i></span>ARBI MPE 1</a>
      <nav>${LINKS.map(([k, t, h]) => `<a href="${base}${h}" class="${k === page ? "on" : ""}">${t}</a>`).join("")}</nav>
      <span class="as-sp"></span>
      <a class="as-gh" href="https://github.com/theprinterlightstudio-lab/MPE-Firmware" target="_blank" rel="noopener" title="Source code and downloads">GITHUB ↗</a>
      ${page === "virtual" ? "" : `<button class="as-v" type="button"><span class="as-led"></span>VIRTUAL ARBI MPE <b>OFF</b></button>`}`;
    document.body.prepend(bar);
    vbtn = bar.querySelector(".as-v");
    if (vbtn) {
      led = vbtn.querySelector(".as-led");
      vbtn.onclick = () => {
        try { localStorage.setItem(KEY, on ? "0" : "1"); } catch (e) {}
        const u = new URL(location.href);
        u.searchParams.delete("virtual");
        u.searchParams.delete("mock");
        location.href = u.toString();
      };
      note = document.createElement("div");
      note.className = "as-note";
      bar.after(note);
      paint();
    } else { vbtn = null; }
  }
  const start = () => { mount(); ping(); setInterval(ping, 1500); };
  if (document.readyState === "loading") window.addEventListener("DOMContentLoaded", start); else start();
})();
