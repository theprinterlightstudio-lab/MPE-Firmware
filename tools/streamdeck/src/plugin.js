// SPDX-License-Identifier: GPL-3.0-only
// ARBI MPE 1: the Stream Deck plugin that plays the Virtual Arbi MPE (web/emu/index.html).
// The plugin runs a WebSocket server on 127.0.0.1:8792; the Virtual Arbi MPE page connects to it by itself and is
// played at its hardware layer (the FM-1's buttons by label, its knobs by detents, its keys), whatever firmware runs
// in it. The page sends back the LEDs and pictures of its screen for the keys and the touch strip.
//   plugin -> page  {t:"btn", b, down}  {t:"enc", role, n}  {t:"key", k, down}  {t:"master", n}
//   page -> plugin  {t:"hello", name}  {t:"leds", leds:[litB, litK, dimB, dimK]}  {t:"img", id:"SCREEN", url} (144 x 144)
//                   {t:"knob", id, label, val, unit, ratio (0..1000, -1: an endless knob: angle), dim, angle}
//                   (id: "K1".."K4", "SELECT", "PRESETS", "ALGORITHM", "MASTER"; K1..K4 as the firmware's cards show them)
import streamDeck, { SingletonAction } from "@elgato/streamdeck";
import { WebSocketServer } from "ws";

const PORT = 8792, UUID = "com.arbi.virtualmpe";
const BTN = ["FX", "SCL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"];
const ROLE = { SELECT: 0, ALGORITHM: 1, PRESETS: 2, K1: 3, K2: 4, K3: 5, K4: 6, MASTER: 7 };
const ROLE_NAME = { SELECT: "SELECT", ALGORITHM: "ALGORITHM", PRESETS: "PRESETS", K1: "KNOB 1", K2: "KNOB 2", K3: "KNOB 3", K4: "KNOB 4", MASTER: "MASTER" };
const NOTE = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
const keyName = (k) => NOTE[(53 + k) % 12] + (Math.floor((53 + k) / 12) - 1);   // key 0 = F3 (MIDI 53)

// ---- the page(s)
const state = { pages: 0, leds: [0, 0, 0, 0], img: {}, knob: {} };
const wss = new WebSocketServer({ host: "127.0.0.1", port: PORT });
const send = (m) => { const s = JSON.stringify(m); for (const c of wss.clients) if (c.readyState === 1) c.send(s); };
wss.on("error", (e) => streamDeck.logger.error(`port ${PORT}: ${e.message}`));
wss.on("connection", (ws) => {
  state.pages++; refreshAll();
  ws.on("message", (raw) => {
    let m; try { m = JSON.parse(raw); } catch { return; }
    if (m.t === "leds" && Array.isArray(m.leds)) { state.leds = m.leds; refreshLeds(); }
    else if (m.t === "img" && typeof m.id === "string" && typeof m.url === "string") { state.img[m.id] = m.url; refreshImg(m.id); }
    else if (m.t === "knob" && ROLE[m.id] !== undefined) { state.knob[m.id] = m; refreshImg(m.id); }
  });
  ws.on("close", () => { state.pages--; refreshAll(); });
});

// ---- key pictures (144 x 144 SVG)
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
function keySvg(label, sub, look) {
  const face = { lit: "#fff4d6", green: "#7dff8a", dim: "#6b685c", off: "#3a3934", none: "#202022" }[look] || "#3a3934";
  const ink = look === "lit" || look === "green" ? "#111" : look === "none" ? "#666" : "#f2f2f2";
  const red = label === "REC" && look !== "lit" ? "#ff3b30" : ink;
  const fs = label.length > 5 ? 30 : 38;
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="144" height="144" viewBox="0 0 144 144">` +
    `<rect width="144" height="144" fill="#1d1d1f"/><rect x="10" y="10" width="124" height="124" rx="18" fill="${face}"/>` +
    `<text x="72" y="${sub ? 74 : 86}" text-anchor="middle" font-family="Arial, Helvetica, sans-serif" font-weight="800" font-size="${fs}" fill="${red}">${esc(label)}</text>` +
    (sub ? `<text x="72" y="108" text-anchor="middle" font-family="Arial, Helvetica, sans-serif" font-weight="700" font-size="${sub.length > 8 ? 16 : 20}" fill="${ink}">${esc(sub)}</text>` : "") +
    `</svg>`;
  return "data:image/svg+xml," + encodeURIComponent(svg);
}
function slitSvg(label, look) {
  const slit = { lit: "#ececee", dim: "#77777b", off: "#3a3a3c", none: "#2a2a2c" }[look];
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="144" height="144" viewBox="0 0 144 144">` +
    `<rect width="144" height="144" fill="#141416"/><rect x="58" y="14" width="28" height="78" rx="14" fill="${slit}"/>` +
    `<text x="72" y="128" text-anchor="middle" font-family="Arial, Helvetica, sans-serif" font-weight="800" font-size="26" fill="#d0d0d4">${esc(label)}</text></svg>`;
  return "data:image/svg+xml," + encodeURIComponent(svg);
}

// ---- the dial's strip (200 x 100): the BANNER knob of the ARBI MPE 1 firmware (ui_draw.c draw_knob_banner): a 270
// degree arc in the knob's colour (an endless knob: a lit tail behind its pointer), a ridged skirt, a brushed
// aluminium cap, a near-black pointer; the label and the value with its unit beside it, white
const KCOL = { K1: "#ff1e1e", K2: "#ff9600", K3: "#28e650", K4: "#00b4ff", SELECT: "#ff2a1e", PRESETS: "#ff2a1e", ALGORITHM: "#ff2a1e", MASTER: "#ffd21e" };
const P = (cx, cy, r, d) => [cx + r * Math.sin(d * Math.PI / 180), cy - r * Math.cos(d * Math.PI / 180)];
function arc(cx, cy, r, a0, a1) {
  if (a1 - a0 >= 359.9) a1 = a0 + 359.9;
  const [x0, y0] = P(cx, cy, r, a0), [x1, y1] = P(cx, cy, r, a1);
  return `M${x0.toFixed(2)} ${y0.toFixed(2)}A${r} ${r} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`;
}
const fit = (t, n) => (t.length > n ? t.slice(0, n - 1) + "…" : t);
function knobSvg(id, k) {
  const cx = 50, cy = 54, ra = 38, w = 9, r = 28, col = k && k.dim ? "#5a5a5e" : KCOL[id] || "#ff2a1e";
  const ratio = k ? k.ratio : -1, endless = !(ratio >= 0);
  const pa = endless ? (k ? k.angle : 0) : -135 + 270 * Math.min(1000, ratio) / 1000;
  let g = `<rect width="200" height="100" fill="#161616"/>`;
  g += `<path d="${endless ? arc(cx, cy, ra, 0, 360) : arc(cx, cy, ra, -135, 135)}" fill="none" stroke="#000" stroke-width="${w}"/>`;
  if (endless) { if (k) g += `<path d="${arc(cx, cy, ra, pa - 54, pa)}" fill="none" stroke="${col}" stroke-width="${w}"/>`; }
  else if (ratio > 0) g += `<path d="${arc(cx, cy, ra, -135, Math.max(-131, pa))}" fill="none" stroke="${col}" stroke-width="${w}"/>`;
  g += `<circle cx="${cx}" cy="${cy}" r="${r}" fill="url(#sk)" stroke="rgba(0,0,0,.55)" stroke-width="1.2"/><g transform="rotate(${pa.toFixed(1)} ${cx} ${cy})">`;
  for (let j = 0; j < 24; j++) {
    const [ax, ay] = P(cx, cy, 19.8, j * 15), [bx, by] = P(cx, cy, r - 1, j * 15);
    g += `<line x1="${ax.toFixed(1)}" y1="${ay.toFixed(1)}" x2="${bx.toFixed(1)}" y2="${by.toFixed(1)}" stroke="rgba(255,255,255,.16)" stroke-width="1.6"/>`;
  }
  g += `</g><circle cx="${cx}" cy="${cy}" r="19.4" fill="url(#cap)" stroke="rgba(255,255,255,.35)" stroke-width="1"/>`;
  g += `<g opacity=".5" filter="url(#sh)">` + [45, 135].map((a) => { const [ax, ay] = P(cx, cy, 17, a), [bx, by] = P(cx, cy, 17, a + 180);
    return `<line x1="${ax.toFixed(1)}" y1="${ay.toFixed(1)}" x2="${bx.toFixed(1)}" y2="${by.toFixed(1)}" stroke="#fff" stroke-width="3.4" stroke-linecap="round"/>`; }).join("") + `</g>`;
  const [p0x, p0y] = P(cx, cy, 4, pa), [p1x, p1y] = P(cx, cy, 23, pa);
  g += `<line x1="${p0x.toFixed(1)}" y1="${p0y.toFixed(1)}" x2="${p1x.toFixed(1)}" y2="${p1y.toFixed(1)}" stroke="#0b0b0c" stroke-width="4" stroke-linecap="round"/>`;
  const label = fit(k ? k.label || ROLE_NAME[id] : ROLE_NAME[id], 10), val = k ? fit(k.val || "", 9) : "", unit = k ? fit(k.unit || "", 5) : "";
  const vs = val.length > 6 ? 22 : 30, F = `font-family="Arial, Helvetica, sans-serif" font-weight="800"`;
  g += `<text x="100" y="34" ${F} font-size="18" fill="#fff">${esc(label)}</text>`;
  if (k) g += `<text x="100" y="72" ${F} font-size="${vs}" fill="#fff">${esc(val)}<tspan font-size="15" font-weight="700" dx="3">${esc(unit)}</tspan></text>`;
  else g += `<text x="100" y="66" ${F} font-size="12" fill="#8a8a8e">open the Virtual</text><text x="100" y="82" ${F} font-size="12" fill="#8a8a8e">Arbi MPE page</text>`;
  const defs = `<defs><linearGradient id="sk" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#6c6c72"/><stop offset=".5" stop-color="#3a3a3f"/><stop offset="1" stop-color="#1c1c1f"/></linearGradient>` +
    `<radialGradient id="cap" cx=".5" cy=".42" r=".62"><stop offset="0" stop-color="#e6e6ea"/><stop offset=".55" stop-color="#b9b9bf"/><stop offset="1" stop-color="#7c7c82"/></radialGradient>` +
    `<filter id="sh" x="-20%" y="-20%" width="140%" height="140%"><feGaussianBlur stdDeviation="1.6"/></filter></defs>`;
  return "data:image/svg+xml," + encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">${defs}${g}</svg>`);
}
const bitOn = (m, i) => ((m >>> i) & 1) === 1;
function btnLook(b) {
  if (!state.pages) return "none";
  const [litB, , dimB] = state.leds, i = BTN.indexOf(b);
  if (i < 0) return "off";
  if (b === "PLAY" && bitOn(litB, 14)) return "green";
  return bitOn(litB, i) ? "lit" : bitOn(dimB, i) ? "dim" : "off";
}

// ---- actions
const held = new Map();                                  // context -> what its press holds (let go on key up)
function pressBtn(b, down) { if (BTN.includes(b)) send({ t: "btn", b: BTN.indexOf(b), down }); }

class ButtonAction extends SingletonAction {             // one of the 14 buttons (+ another held with it), mirror / latch
  manifestId = `${UUID}.button`;
  draw(a, s) { a.setImage(keySvg(s.label || s.button || "PLAY", s.with ? "+ " + s.with : (s.mode === "latch" && held.get(a.id) ? "LATCHED" : ""), btnLook(s.button || "PLAY"))); }
  onWillAppear(ev) { this.draw(ev.action, ev.payload.settings); }
  onDidReceiveSettings(ev) { this.draw(ev.action, ev.payload.settings); }
  onKeyDown(ev) {
    const s = ev.payload.settings, b = s.button || "PLAY";
    if (s.mode === "latch") {
      const on = !held.get(ev.action.id);
      held.set(ev.action.id, on);
      if (s.with) pressBtn(s.with, on);
      pressBtn(b, on);
      this.draw(ev.action, s);
      return;
    }
    if (s.with) pressBtn(s.with, true);
    pressBtn(b, true);
  }
  onKeyUp(ev) {
    const s = ev.payload.settings;
    if (s.mode === "latch") return;
    pressBtn(s.button || "PLAY", false);
    if (s.with) pressBtn(s.with, false);
  }
}

class StepAction extends SingletonAction {               // a knob a detent at a time (held: repeats)
  manifestId = `${UUID}.step`;
  timers = new Map();
  draw(a, s) { const r = s.role || "ALGORITHM", d = +(s.dir || 1); a.setImage(keySvg(d > 0 ? "▶" : "◀", ROLE_NAME[r], state.pages ? "off" : "none")); }
  onWillAppear(ev) { this.draw(ev.action, ev.payload.settings); }
  onDidReceiveSettings(ev) { this.draw(ev.action, ev.payload.settings); }
  turn(s) { const r = s.role || "ALGORITHM", n = (+(s.dir || 1)) * Math.max(1, +(s.size || 1));
    if (r === "MASTER") send({ t: "master", n }); else send({ t: "enc", role: ROLE[r], n }); }
  onKeyDown(ev) {
    const s = ev.payload.settings, id = ev.action.id;
    this.turn(s);
    clearTimeout(this.timers.get(id));
    this.timers.set(id, setTimeout(() => this.timers.set(id, setInterval(() => this.turn(s), 90)), 420));
  }
  onKeyUp(ev) { const t = this.timers.get(ev.action.id); clearTimeout(t); clearInterval(t); this.timers.delete(ev.action.id); }
}

class KeybedAction extends SingletonAction {             // one rubber key, F3 .. G5
  manifestId = `${UUID}.keybed`;
  key(s) { return Math.max(0, Math.min(26, +(s.key ?? 0))); }
  draw(a, s) {
    const k = this.key(s), [, litK, , dimK] = state.leds;
    a.setImage(slitSvg(keyName(k), !state.pages ? "none" : bitOn(litK, k) ? "lit" : bitOn(dimK, k) ? "dim" : "off"));
  }
  onWillAppear(ev) { this.draw(ev.action, ev.payload.settings); }
  onDidReceiveSettings(ev) { this.draw(ev.action, ev.payload.settings); }
  onKeyDown(ev) { send({ t: "key", k: this.key(ev.payload.settings), down: true }); }
  onKeyUp(ev) { send({ t: "key", k: this.key(ev.payload.settings), down: false }); }
}

class ScreenAction extends SingletonAction {             // the screen, small (a key)
  manifestId = `${UUID}.screen`;
  onWillAppear(ev) { const u = state.img.SCREEN; if (u) ev.action.setImage(u); }
  onKeyDown() {}
}

class DialAction extends SingletonAction {               // a knob on a dial; its part of the screen on the strip
  manifestId = `${UUID}.dial`;
  role(s) { return ROLE[s.role] !== undefined ? s.role : "K1"; }
  draw(a, s) { const r = this.role(s); a.setFeedback({ knob: knobSvg(r, state.pages ? state.knob[r] : null) }); }
  onWillAppear(ev) { this.draw(ev.action, ev.payload.settings); }
  onDidReceiveSettings(ev) { this.draw(ev.action, ev.payload.settings); }
  onDialRotate(ev) {
    const s = ev.payload.settings, r = this.role(s), n = ev.payload.ticks * Math.max(1, +(s.speed || 1));
    if (r === "MASTER") send({ t: "master", n }); else send({ t: "enc", role: ROLE[r], n });
  }
  onDialDown(ev) { const b = ev.payload.settings.press; if (b && b !== "NONE") pressBtn(b, true); }
  onDialUp(ev) { const b = ev.payload.settings.press; if (b && b !== "NONE") pressBtn(b, false); }
  onTouchTap(ev) {
    const b = ev.payload.settings.press;
    if (b && b !== "NONE") { pressBtn(b, true); setTimeout(() => pressBtn(b, false), 80); }
  }
}

const A = { button: new ButtonAction(), step: new StepAction(), keybed: new KeybedAction(), screen: new ScreenAction(), dial: new DialAction() };
for (const a of Object.values(A)) streamDeck.actions.registerAction(a);

async function each(a, fn) { for (const x of a.actions) { try { await fn(x, await x.getSettings()); } catch {} } }
function refreshLeds() {
  each(A.button, (x, s) => A.button.draw(x, s));
  each(A.keybed, (x, s) => A.keybed.draw(x, s));
}
function refreshImg(id) {
  if (id === "SCREEN") { for (const x of A.screen.actions) x.setImage(state.img.SCREEN); return; }
  each(A.dial, (x, s) => { if (A.dial.role(s) === id) A.dial.draw(x, s); });
}
function refreshAll() {
  if (!state.pages) { state.img = {}; state.knob = {}; }
  refreshLeds();
  each(A.step, (x, s) => A.step.draw(x, s));
  each(A.dial, (x, s) => A.dial.draw(x, s));
}
streamDeck.connect();
