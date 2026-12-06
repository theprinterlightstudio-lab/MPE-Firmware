/* ARBI MPE 1 Stream Deck bridge for OTHER firmwares' Virtual devices (FMini-1, JIANT, OberVave, InfeKt, any Felucca
 * emulator). Drop-in: tools/streamdeck/bridge/add-streamdeck.py puts this file inline at the top of an emulator page.
 * It changes nothing in the page: it watches the page's AudioWorkletNode (the Virtual device) and talks to the
 * Stream Deck plugin (ws://127.0.0.1:8792, tools/streamdeck) at the device's hardware layer:
 *   plugin -> here  {t:"btn", b, down} (b = panel.c label bit: FX SCL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+)
 *                   {t:"key", k, down} (0..26)  {t:"enc", role, n} (0 SELECT 1 ALGORITHM 2 PRESETS 3..6 K1..K4)
 *                   {t:"master", n} (detents)
 *   here -> plugin  hello, leds [litB, litK, dimB, dimK], knob {id,label,val,unit,ratio,dim,angle}, img SCREEN (144 px)
 * Three device protocols, picked by the processor's name:
 *   "felucca"  (Felucca family)  {type:"buttons", mask} {type:"keys", mask} {type:"enc", role, n} {type:"master", value 0..1023}
 *                                back: {leds, fb, cards?}  (cards: the four knob cards, when the build has the WEB_CARD hook)
 *   "obervave" (OberVave sim)    {t:"btn", b, down} {t:"key", k, down} {t:"enc", e, steps} {t:"master", v 0..1023}
 *                                back: {t:"frame", fb, leds, keys, glow}
 *   "emu-proc" (InfeKt)          {t:"btn", m} {t:"key", k, v} {t:"enc", r, n} {t:"master", v 0..4096}   back: {t:"lt", l}, {t:"fb"}
 * The page's own panel keeps working; held buttons / keys from both are merged. */
(function () {
  "use strict";
  if (window.__arbiSdBridge || typeof window.AudioWorkletNode !== "function") return;
  window.__arbiSdBridge = true;
  const Base = window.AudioWorkletNode;
  const ROLE_ID = ["SELECT", "ALGORITHM", "PRESETS", "K1", "K2", "K3", "K4"];
  const ROLE_NAME = ["SELECT", "ALGORITHM", "PRESETS", "KNOB 1", "KNOB 2", "KNOB 3", "KNOB 4"];
  const OB_BTN = [2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0, 1];      // label bit -> OberVave BTN_*
  const OB_ENC = [0, 1, 6, 2, 3, 4, 5];                               // role -> OberVave ENC_*
  const S = { node: null, kind: "", post: null, ws: null, wait: 2000, pageB: 0, pageK: 0, sdB: 0, sdK: 0,
              master: 700, masterMax: 1023, angle: [0, 0, 0, 0, 0, 0, 0], cards: null, leds: "", knob: {}, scr: "", scrT: 0, scrTm: 0 };

  function send(m) { if (S.ws && S.ws.readyState === 1) S.ws.send(JSON.stringify(m)); }

  // ---- the device: watch what the page sends (held masks, knobs, MASTER) and what comes back
  class Watched extends Base {
    constructor(ctx, name, opts) {
      super(ctx, name, opts);
      const kind = name === "obervave" ? "ob" : name === "emu-proc" ? "ik" : "fel";
      if (kind === "ob" && opts && opts.processorOptions && opts.processorOptions.master >= 0) S.master = opts.processorOptions.master | 0;
      if (kind === "ik") { S.master = 2048; S.masterMax = 4096; }
      S.node = this; S.kind = kind; S.pageB = S.pageK = 0;
      const port = this.port, post = port.postMessage.bind(port);
      S.post = post;
      port.postMessage = (m, tr) => post(outgoing(m), tr);
      port.addEventListener("message", (e) => incoming(e.data));
      setTimeout(connect, 300);
    }
  }
  try { Object.defineProperty(Watched, "name", { value: "AudioWorkletNode" }); } catch (e) {}
  window.AudioWorkletNode = Watched;

  function outgoing(m) {                       // the page's own messages: remember, and add what the Stream Deck holds
    if (!m || typeof m !== "object") return m;
    if (S.kind === "fel") {
      if (m.type === "buttons") { S.pageB = m.mask >>> 0; return { ...m, mask: (S.pageB | S.sdB) >>> 0 }; }
      if (m.type === "keys") { S.pageK = m.mask >>> 0; return { ...m, mask: (S.pageK | S.sdK) >>> 0 }; }
      if (m.type === "enc" && m.role >= 0 && m.role < 7) { turned(m.role, m.n | 0); }
      if ((m.type === "master" && m.value >= 0) || (m.type === "load" && m.master >= 0)) { S.master = (m.type === "load" ? m.master : m.value) | 0; knobs(); }
    } else if (S.kind === "ik") {
      if (m.t === "btn") { S.pageB = m.m >>> 0; return { ...m, m: (S.pageB | S.sdB) >>> 0 }; }
      if (m.t === "enc" && m.r >= 0 && m.r < 7) turned(m.r, m.n | 0);
      if (m.t === "master" && m.v >= 0) { S.master = m.v | 0; knobs(); }
    } else if (S.kind === "ob") {
      if (m.t === "enc") { const r = OB_ENC.indexOf(m.e); if (r >= 0) turned(r, m.steps | 0); }
      if (m.t === "master" && m.v >= 0) { S.master = m.v | 0; knobs(); }
    }
    return m;
  }
  function turned(role, n) { S.angle[role] = (S.angle[role] + n * 18) % 360; knobs(); }

  function incoming(m) {
    if (!m || typeof m !== "object") return;
    if (m.cards) S.cards = m.cards;              // (kept while no plugin is there: they come again only when they change)
    if (!S.ws) return;
    if (S.kind === "fel") {
      if (m.leds) leds([m.leds[0], m.leds[1], m.leds[2], m.leds[3]]);
      if (m.cards) knobs();
      if (m.fb) screen();
    } else if (S.kind === "ob" && m.t === "frame") {
      if (m.leds !== undefined) {
        let lit = 0;
        for (let i = 0; i < 14; i++) if ((m.leds >> OB_BTN[i]) & 1) lit |= 1 << i;
        leds([lit, m.keys >>> 0, 0, (m.glow >>> 0) & ~(m.keys >>> 0)]);
      }
      if (m.fb) screen();
    } else if (S.kind === "ik") {
      if (m.t === "lt" && m.l) {
        let lb = 0, db = 0, lk = 0, dk = 0;
        for (let i = 0; i < 14; i++) { const x = m.l[i]; if (x > 0.6) lb |= 1 << i; else if (x > 0.05) db |= 1 << i; }
        for (let i = 0; i < 27; i++) { const x = m.l[14 + i]; if (x > 0.6) lk |= 1 << i; else if (x > 0.05) dk |= 1 << i; }
        leds([lb, lk, db, dk]);
      }
      if (m.t === "fb") screen();
    }
  }

  // ---- the Stream Deck's input, as the device's hardware
  function sdIn(m) {
    if (!S.post) return;
    if (m.t === "btn" && m.b >= 0 && m.b < 14) {
      const bit = 1 << m.b;
      S.sdB = m.down ? S.sdB | bit : S.sdB & ~bit;
      if (S.kind === "fel") S.post({ type: "buttons", mask: (S.pageB | S.sdB) >>> 0 });
      else if (S.kind === "ik") S.post({ t: "btn", m: (S.pageB | S.sdB) >>> 0 });
      else S.post({ t: "btn", b: OB_BTN[m.b], down: m.down ? 1 : 0 });
    } else if (m.t === "key" && m.k >= 0 && m.k < 27) {
      const bit = 1 << m.k;
      S.sdK = m.down ? S.sdK | bit : S.sdK & ~bit;
      if (S.kind === "fel") S.post({ type: "keys", mask: (S.pageK | S.sdK) >>> 0 });
      else if (S.kind === "ik") S.post({ t: "key", k: m.k, v: m.down ? 100 : 0 });
      else S.post({ t: "key", k: m.k, down: m.down ? 1 : 0 });
    } else if (m.t === "enc" && m.role >= 0 && m.role < 7) {
      const n = Math.max(-20, Math.min(20, m.n | 0));
      if (!n) return;
      if (S.kind === "fel") S.post({ type: "enc", role: m.role, n });
      else if (S.kind === "ik") S.post({ t: "enc", r: m.role, n });
      else S.post({ t: "enc", e: OB_ENC[m.role], steps: n });
      turned(m.role, n);
    } else if (m.t === "master") {
      S.master = Math.max(0, Math.min(S.masterMax, S.master + (m.n | 0) * Math.round(S.masterMax / 64)));
      if (S.kind === "fel") S.post({ type: "master", value: S.master });
      else S.post({ t: "master", v: S.master });
      knobs();
    }
  }
  function releaseAll() {                      // the plugin went away: let go of what it held
    if (!S.sdB && !S.sdK) return;
    const b = S.sdB, k = S.sdK;
    for (let i = 0; i < 14; i++) if (b & (1 << i)) sdIn({ t: "btn", b: i, down: false });
    for (let i = 0; i < 27; i++) if (k & (1 << i)) sdIn({ t: "key", k: i, down: false });
  }

  // ---- back to the Stream Deck
  function leds(l) {
    const v = l.map((x) => x >>> 0), k = v.join(",");
    if (k !== S.leds) { S.leds = k; send({ t: "leds", leds: v }); }
  }
  function knobs() {
    if (!S.ws) return;
    for (let r = 0; r <= 7; r++) {
      let m;
      if (r === 7) m = { id: "MASTER", label: "MASTER", val: String(Math.round(S.master * 100 / S.masterMax)), unit: "%",
                         ratio: Math.round(S.master * 1000 / S.masterMax), dim: 0, angle: Math.round(-135 + 270 * S.master / S.masterMax) };
      else {
        const c = S.cards && r >= 3 ? S.cards[r - 3] : null;
        m = c && (c.label || c.val) ? { label: c.label, val: c.val, unit: c.unit, ratio: c.ratio, dim: c.dim }
          : { label: ROLE_NAME[r], val: "", unit: "", ratio: -1, dim: 0 };
        m.id = ROLE_ID[r]; m.angle = Math.round(S.angle[r]);
      }
      const key = JSON.stringify(m);
      if (S.knob[m.id] !== key) { S.knob[m.id] = key; send({ t: "knob", ...m }); }
    }
  }
  const cv = document.createElement("canvas");
  cv.width = cv.height = 144;
  function screenCanvas() {                    // the page's 240 x 240 screen (else its largest canvas)
    let best = null, area = 0;
    for (const c of document.querySelectorAll("canvas")) {
      if (c === cv) continue;
      if (c.width === 240 && c.height === 240) return c;
      if (c.width * c.height > area) { area = c.width * c.height; best = c; }
    }
    return best;
  }
  function screen(now) {                       // five times a second at most, a little after the page has drawn it
    if (!S.ws) return;
    const t = performance.now();
    if (!now) { if (!S.scrTm) S.scrTm = setTimeout(() => { S.scrTm = 0; screen(true); }, Math.max(40, 200 - (t - S.scrT))); return; }
    S.scrT = t;
    const src = screenCanvas();
    if (!src) return;
    const c = cv.getContext("2d");
    c.imageSmoothingEnabled = true; c.imageSmoothingQuality = "high";
    try { c.drawImage(src, 0, 0, 144, 144); } catch (e) { return; }
    const u = cv.toDataURL("image/png");
    if (u !== S.scr) { S.scr = u; send({ t: "img", id: "SCREEN", url: u }); }
  }

  // ---- the plugin's socket (reconnects by itself)
  function connect() {
    if (S.ws) return;
    let ws;
    try { ws = new WebSocket("ws://127.0.0.1:8792"); } catch (e) { setTimeout(connect, S.wait); return; }
    ws.onopen = () => { S.ws = ws; S.wait = 2000; S.leds = ""; S.knob = {}; S.scr = "";
      send({ t: "hello", name: document.title || "Virtual device" }); knobs(); screen(true); };
    ws.onmessage = (e) => { let m; try { m = JSON.parse(e.data); } catch (x) { return; } sdIn(m); };
    ws.onclose = () => { if (S.ws === ws) S.ws = null; releaseAll(); S.wait = Math.min(S.wait * 1.5, 15000); setTimeout(connect, S.wait); };
    ws.onerror = () => {};
  }
  window.arbiStreamDeck = S;                    // (for a look in the console)
})();
