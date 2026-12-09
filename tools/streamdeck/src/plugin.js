// SPDX-License-Identifier: GPL-3.0-only
// ARBI MPE 1: the Stream Deck plugin that plays the Virtual Arbi MPE (web/emu/index.html).
// The plugin runs a WebSocket server on 127.0.0.1:8792; the Virtual Arbi MPE page connects to it by itself and is
// played at its hardware layer (the FM-1's buttons by label, its knobs by detents, its keys), whatever firmware runs
// in it. The page sends back the LEDs and pictures of its screen for the keys and the touch strip.
//   plugin -> page  {t:"btn", b, down}  {t:"enc", role, n}  {t:"key", k, down}  {t:"master", n}
//   page -> plugin  {t:"hello", name}  {t:"leds", leds:[litB, litK, dimB, dimK]}  {t:"img", id:"SCREEN", url} (144 x 144)
//                   {t:"knob", id, label, val, unit, ratio (0..1000, -1: an endless knob: angle), dim, angle}
//                   (id: "K1".."K4", "SELECT", "PRESETS", "ALGORITHM", "MASTER"; K1..K4 as the firmware's cards show them)
//                   {t:"img", id:"PRESET", url} (200 x 100: the sound's category, engine, name, track, drawn by the firmware)
//                   {t:"img", id:"VIS0".."VIS5", url} (200 x 100: the VISUALIZER strips, ten a second, while asked for)
//   plugin -> page  {t:"resend"} (back from DIRECT mode: send everything again)
//   DIRECT mode (the FM-1 USB key, fm1direct.js): the plugin plays the FM-1 itself over USB MIDI, no page
//   plugin -> page  {t:"vis", modes:[..]} the visualizers on the dials (0 SCOPE 1 OSC 2 SPECTRUM 3 LFO 4 ORBIT 5 MPE)
import streamDeck, { SingletonAction } from "@elgato/streamdeck";
import { WebSocketServer } from "ws";
import { createDirect } from "./fm1direct.js";

const PORT = 8792, UUID = "com.arbi.virtualmpe";
const BTN = ["FX", "SCL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"];
const ROLE = { SELECT: 0, ALGORITHM: 1, PRESETS: 2, K1: 3, K2: 4, K3: 5, K4: 6, MASTER: 7 };
const ROLE_NAME = { SELECT: "SELECT", ALGORITHM: "ALGORITHM", PRESETS: "PRESETS", K1: "KNOB 1", K2: "KNOB 2", K3: "KNOB 3", K4: "KNOB 4", MASTER: "MASTER" };
const NOTE = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
const keyName = (k) => NOTE[(53 + k) % 12] + (Math.floor((53 + k) / 12) - 1);   // key 0 = F3 (MIDI 53)

// ---- the page(s)
const state = { pages: 0, leds: [0, 0, 0, 0], img: {}, knob: {} };
const wss = new WebSocketServer({ host: "127.0.0.1", port: PORT });
const toPage = (m) => { const s = JSON.stringify(m); for (const c of wss.clients) if (c.readyState === 1) c.send(s); };
// DIRECT mode (fm1direct.js): the FM-1 over USB, no page. The inputs go to the FM-1; its face (LEDs, sound, cards) back
const angle = [0, 0, 0, 0, 0, 0, 0];                      // (direct: the endless knobs' pointers, turned from here)
const direct = createDirect({
  log: (t) => streamDeck.logger.info(t),
  onState: () => { usbCheck(); refreshAll(); refreshLink(); fm1Tell(); },
  onRaw: (d) => { if (follower && fm1Sent) wsTo(follower, { t: "fm1", data: d }); },
  onFace: (f) => {
    const leds = f.leds.join(","), was = state.leds.join(",");
    state.leds = f.leds;
    if (leds !== was) refreshLeds();
    f.cards.forEach((c, i) => { const id = "K" + (i + 1), k = c.label || c.val ? { id, ...c, angle: angle[3 + i] } : { id, label: "", val: "", unit: "", ratio: -1, dim: 0, angle: angle[3 + i] };
      if (JSON.stringify(state.knob[id]) !== JSON.stringify(k)) { state.knob[id] = k; refreshImg(id); } });
    const pk = { id: "PRESETS", label: "PRESETS", val: "", unit: "", ratio: -1, dim: 0, angle: angle[2], name: f.name };
    if (JSON.stringify(state.knob.PRESETS) !== JSON.stringify(pk)) { state.knob.PRESETS = pk; refreshImg("PRESETS"); }
    const u = presetFace(f);
    if (u !== state.img.PRESET) { state.img.PRESET = u; refreshImg("PRESET"); }
  },
});
// The page that follows the FM-1 (the first one connected): with the USB link on, the plugin holds the FM-1's port, so
// that page's FM-1 link goes through here (all FM-1 frames to it, its op 3 / 6 / backup frames to the FM-1). It then
// plays along (its own sound, the screen, the visualizers) and our keys/buttons/knobs go to it, it presses the FM-1.
let follower = null, fm1Sent = false;
const wsTo = (ws, m) => { try { if (ws.readyState === 1) ws.send(JSON.stringify(m)); } catch {} };
function fm1Tell(force) {
  const on = !!follower && direct.on && direct.state().open;
  direct.follow(!!follower && direct.on);
  if (follower && (force || on !== fm1Sent)) wsTo(follower, { t: "fm1", on });
  fm1Sent = on;
}
// usb(): the FM-1 USB link is on AND the FM-1 is there (port open, answering). Only then do the presses go to the FM-1;
// otherwise (link on but the FM-1 not found / its port held by the page or another program / no answer) they go to the
// page, as with the link off: nothing is dropped.
const usb = () => { if (!direct.on) return false; const d = direct.state(); return d.open && (d.alive || d.connecting); };
let usbWas = false;
function usbCheck() { const u = usb(); if (u !== usbWas) { usbWas = u; toPage({ t: "resend" }); } }
const live = () => (usb() ? direct.state().alive : state.pages > 0);
let inLog = 0;                                           // (the plugin's log: where the presses go, a few at a time)
const route = (m, to) => { if (inLog < 40) { inLog++; streamDeck.logger.info(`input ${JSON.stringify(m)} -> ${to}`); } };
setInterval(() => { inLog = 0; }, 10000);
const send = (m) => {
  if (!usb()) { route(m, state.pages ? `page (${state.pages})` : "nowhere: no page connected, FM-1 USB link " + (direct.on ? "on but the FM-1 is not there" : "off")); return toPage(m); }
  route(m, fm1Sent && follower ? "page, which presses the FM-1" : "FM-1 over USB");
  if (m.t === "enc" && m.role >= 0 && m.role < 7) {
    angle[m.role] = (angle[m.role] + (m.n | 0) * 18) % 360;
    const id = ["SELECT", "ALGORITHM", "PRESETS", "K1", "K2", "K3", "K4"][m.role];
    if (state.knob[id]) { state.knob[id] = { ...state.knob[id], angle: angle[m.role] }; refreshImg(id); }
  }
  if (fm1Sent && follower) wsTo(follower, m);              // (the page presses the FM-1 with its own and ours together)
  else direct.input(m);
};
wss.on("error", (e) => streamDeck.logger.error(`port ${PORT}: ${e.message}`));
wss.on("connection", (ws) => {
  state.pages++; if (!usb()) refreshAll(); visTell(true);
  if (!follower) { follower = ws; fm1Sent = false; fm1Tell(true); }
  ws.on("message", (raw) => {
    let m; try { m = JSON.parse(raw); } catch { return; }
    if (m.t === "fm1out") { if (ws === follower && fm1Sent) direct.raw(m.data); return; }
    if (usb()) {                                           // (direct mode: the FM-1 is the source; the page still gives
      if (m.t === "img" && typeof m.url === "string" && (m.id === "SCREEN" || /^VIS\d$/.test(m.id))) { state.img[m.id] = m.url; refreshImg(m.id); }
      return;                                              //  the screen and the visualizers, which the FM-1 cannot send)
    }
    if (m.t === "leds" && Array.isArray(m.leds)) { state.leds = m.leds; refreshLeds(); }
    else if (m.t === "img" && typeof m.id === "string" && typeof m.url === "string") { state.img[m.id] = m.url; refreshImg(m.id); }
    else if (m.t === "knob" && ROLE[m.id] !== undefined) { state.knob[m.id] = m; refreshImg(m.id); }
  });
  ws.on("close", () => {
    if (ws === follower) { follower = [...wss.clients].find((c) => c !== ws && c.readyState === 1) || null; fm1Sent = false; fm1Tell(true); }
    state.pages--; if (!usb()) refreshAll(); });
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
  if (k && k.name !== undefined) {                         // PRESETS: the sound's name in red under the title
    const nm = fit(k.name || "-", 12), ns = nm.length > 9 ? 13 : nm.length > 6 ? 16 : 20;
    g += `<text x="100" y="64" ${F} font-size="${ns}" fill="#ff2a1e">${esc(nm)}</text>`;
  } else if (k) g += `<text x="100" y="72" ${F} font-size="${vs}" fill="#fff">${esc(val)}<tspan font-size="15" font-weight="700" dx="3">${esc(unit)}</tspan></text>`;
  else g += `<text x="100" y="66" ${F} font-size="12" fill="#8a8a8e">open the Virtual</text><text x="100" y="82" ${F} font-size="12" fill="#8a8a8e">Arbi MPE page</text>`;
  const defs = `<defs><linearGradient id="sk" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#6c6c72"/><stop offset=".5" stop-color="#3a3a3f"/><stop offset="1" stop-color="#1c1c1f"/></linearGradient>` +
    `<radialGradient id="cap" cx=".5" cy=".42" r=".62"><stop offset="0" stop-color="#e6e6ea"/><stop offset=".55" stop-color="#b9b9bf"/><stop offset="1" stop-color="#7c7c82"/></radialGradient>` +
    `<filter id="sh" x="-20%" y="-20%" width="140%" height="140%"><feGaussianBlur stdDeviation="1.6"/></filter></defs>`;
  return "data:image/svg+xml," + encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">${defs}${g}</svg>`);
}
const bitOn = (m, i) => ((m >>> i) & 1) === 1;
function btnLook(b) {
  if (!live()) return "none";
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
  draw(a, s) { const r = s.role || "ALGORITHM", d = +(s.dir || 1); a.setImage(keySvg(d > 0 ? "▶" : "◀", ROLE_NAME[r], live() ? "off" : "none")); }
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
    a.setImage(slitSvg(keyName(k), !live() ? "none" : bitOn(litK, k) ? "lit" : bitOn(dimK, k) ? "dim" : "off"));
  }
  onWillAppear(ev) { this.draw(ev.action, ev.payload.settings); }
  onDidReceiveSettings(ev) { this.draw(ev.action, ev.payload.settings); }
  onKeyDown(ev) { send({ t: "key", k: this.key(ev.payload.settings), down: true }); }
  onKeyUp(ev) { send({ t: "key", k: this.key(ev.payload.settings), down: false }); }
}

class ScreenAction extends SingletonAction {             // the screen, small (a key)
  manifestId = `${UUID}.screen`;
  onWillAppear(ev) { const u = state.pages && state.img.SCREEN; ev.action.setImage(u || keySvg("SCREEN", "open the page", "none")); }
  onKeyDown() {}
}

class DialAction extends SingletonAction {               // a knob on a dial; its part of the screen on the strip
  manifestId = `${UUID}.dial`;
  role(s) { return ROLE[s.role] !== undefined ? s.role : "K1"; }
  draw(a, s) { const r = this.role(s); a.setFeedback({ knob: knobSvg(r, live() ? state.knob[r] || (usb() ? { label: ROLE_NAME[r], val: r === "MASTER" ? "FM-1" : "", unit: "", ratio: -1, angle: 0, dim: 0 } : null) : null) }); }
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

// the PRESET strip as the firmware draws it (web/emu/felucca_web.c web_strip_draw: the LCD's fonts, BANNER colours);
// before a page is there, a placeholder in the same look
function presetIdle() {
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">` +
    `<rect width="200" height="100" fill="#780000"/><rect x="0.5" y="0.5" width="199" height="99" fill="none" stroke="#ff1e1e"/>` +
    `<text x="8" y="21" font-family="Arial, Helvetica, sans-serif" font-weight="700" font-size="14" fill="#f2f2f2">PRESET</text>` +
    `<rect x="8" y="28" width="184" height="1" fill="#ff1e1e"/>` +
    `<text x="100" y="62" text-anchor="middle" font-family="Arial, Helvetica, sans-serif" font-weight="800" font-size="20" fill="#ffdc00">VIRTUAL ARBI MPE</text>` +
    `<text x="8" y="90" font-family="Arial, Helvetica, sans-serif" font-weight="700" font-size="11" fill="#c8c8c8">switch it on in the browser</text></svg>`;
  return "data:image/svg+xml," + encodeURIComponent(svg);
}
class PresetAction extends SingletonAction {             // the sound's name and category on the strip; turning: PRESETS
  manifestId = `${UUID}.preset`;
  turn(s) { return ROLE[s.turn] !== undefined || s.turn === "NONE" ? s.turn : "PRESETS"; }
  draw(a) { a.setFeedback({ knob: live() && state.img.PRESET ? state.img.PRESET : presetIdle() }); }
  onWillAppear(ev) { this.draw(ev.action); }
  onDidReceiveSettings(ev) { this.draw(ev.action); }
  onDialRotate(ev) {
    const s = ev.payload.settings, r = this.turn(s), n = ev.payload.ticks * Math.max(1, +(s.speed || 1));
    if (r === "NONE") return;
    if (r === "MASTER") send({ t: "master", n }); else send({ t: "enc", role: ROLE[r], n });
  }
  onDialDown(ev) { const b = ev.payload.settings.press; if (b && b !== "NONE") pressBtn(b, true); }
  onDialUp(ev) { const b = ev.payload.settings.press; if (b && b !== "NONE") pressBtn(b, false); }
  onTouchTap(ev) {
    const b = ev.payload.settings.press;
    if (b && b !== "NONE") { pressBtn(b, true); setTimeout(() => pressBtn(b, false), 80); }
  }
}

// the VISUALIZER: one of the firmware's graphs on the strip (web/emu/felucca_web.c web_vis_draw); turning picks the next
const VIS = ["SCOPE", "OSC", "SPECTRUM", "LFO", "ORBIT", "MPE"];
function visIdle(mode) {
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">` +
    `<rect width="200" height="100" fill="#000"/><rect x="3" y="0" width="194" height="100" rx="5" fill="#161616"/>` +
    `<text x="10" y="18" font-family="Arial, Helvetica, sans-serif" font-weight="700" font-size="12" fill="#9a9a9e">${esc(VIS[mode])}</text>` +
    `<path d="M12 60 Q 36 30 60 60 T 108 60 T 156 60 T 188 60" fill="none" stroke="#ff2a1e" stroke-width="2"/>` +
    `<text x="100" y="90" text-anchor="middle" font-family="Arial, Helvetica, sans-serif" font-weight="700" font-size="11" fill="#9a9a9e">switch on the Virtual Arbi MPE</text></svg>`;
  return "data:image/svg+xml," + encodeURIComponent(svg);
}
const visMode = new Map();                                // action id -> its mode (for the page's list)
function visModes() { return [...new Set(visMode.values())].sort(); }
let visSent = "";
function visTell(force) { const m = visModes(), k = m.join(","); if (force || k !== visSent) { visSent = k; toPage({ t: "vis", modes: m }); } }   // (always the page's: direct mode too)
class VisAction extends SingletonAction {
  manifestId = `${UUID}.vis`;
  mode(s) { const m = VIS.indexOf(s.mode); return m >= 0 ? m : 0; }
  draw(a, s) { const m = this.mode(s), u = state.pages ? state.img["VIS" + m] : null; a.setFeedback({ knob: u || visIdle(m) }); }
  onWillAppear(ev) { visMode.set(ev.action.id, this.mode(ev.payload.settings)); visTell(); this.draw(ev.action, ev.payload.settings); }
  onWillDisappear(ev) { visMode.delete(ev.action.id); visTell(); }
  onDidReceiveSettings(ev) { visMode.set(ev.action.id, this.mode(ev.payload.settings)); visTell(); this.draw(ev.action, ev.payload.settings); }
  async onDialRotate(ev) {
    const s = ev.payload.settings;
    if (s.turn && s.turn !== "MODE") {                    // (or a knob of the FM-1)
      const n = ev.payload.ticks;
      if (s.turn === "MASTER") send({ t: "master", n }); else if (ROLE[s.turn] !== undefined) send({ t: "enc", role: ROLE[s.turn], n });
      return;
    }
    const m = ((this.mode(s) + (ev.payload.ticks > 0 ? 1 : -1)) % VIS.length + VIS.length) % VIS.length;
    const ns = { ...s, mode: VIS[m] };
    await ev.action.setSettings(ns);
    visMode.set(ev.action.id, m); visTell(); this.draw(ev.action, ns);
  }
  onDialDown(ev) { const b = ev.payload.settings.press; if (b && b !== "NONE") pressBtn(b, true); }
  onDialUp(ev) { const b = ev.payload.settings.press; if (b && b !== "NONE") pressBtn(b, false); }
  onTouchTap(ev) {
    const b = ev.payload.settings.press;
    if (b && b !== "NONE") { pressBtn(b, true); setTimeout(() => pressBtn(b, false), 80); }
  }
}

// DIRECT mode's PRESET strip, drawn here in the firmware's BANNER look (the FM-1 sends the texts, not pictures)
function presetFace(f) {
  const nm = f.name || f.engine || "-", ns = nm.length > 12 ? 18 : nm.length > 9 ? 22 : nm.length > 6 ? 26 : 30;
  const F = `font-family="Arial, Helvetica, sans-serif" font-weight="800"`;
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">` +
    `<rect width="200" height="100" fill="#780000"/><rect x="0.5" y="0.5" width="199" height="99" fill="none" stroke="#ff1e1e"/>` +
    `<text x="8" y="22" ${F} font-size="15" fill="#f2f2f2">${esc(f.cat === "-" ? "SOUND" : f.cat)}</text>` +
    `<text x="192" y="22" text-anchor="end" ${F} font-size="15" fill="#f2f2f2">${esc(f.engine)}</text>` +
    `<rect x="8" y="28" width="184" height="1" fill="#ff1e1e"/>` +
    `<text x="100" y="${58 + ns / 3}" text-anchor="middle" ${F} font-size="${ns}" fill="#ffdc00">${esc(nm)}</text>` +
    `<text x="8" y="91" ${F} font-size="11" fill="#c8c8c8">TR${f.sel + 1}${f.user ? "  USER " + f.user : ""}${f.playing ? "  \u25B6" : ""}</text></svg>`;
  return "data:image/svg+xml," + encodeURIComponent(svg);
}

// the FM-1 USB key: DIRECT mode on / off (kept in the plugin's global settings), its state on the key
const link = { on: false, port: "" };
function linkSvg() {
  const d = direct.state(), F = `font-family="Arial, Helvetica, sans-serif" font-weight="800"`;
  const [face, ink, sub] = !link.on ? ["#3a3934", "#f2f2f2", "OFF"] : d.alive ? ["#7dff8a", "#111", d.face ? "LINKED" : "LINKED*"] : d.connecting ? ["#f5b70a", "#111", "LINKING"] : d.open ? ["#f5b70a", "#111", "NO ANSWER"] : d.miss < 3 ? ["#f5b70a", "#111", "SEARCHING"] : ["#ff3b30", "#fff", "NOT FOUND"];
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="144" height="144" viewBox="0 0 144 144"><rect width="144" height="144" fill="#1d1d1f"/>` +
    `<rect x="10" y="10" width="124" height="124" rx="18" fill="${face}"/>` +
    `<text x="72" y="58" text-anchor="middle" ${F} font-size="26" fill="${ink}">FM-1</text>` +
    `<text x="72" y="88" text-anchor="middle" ${F} font-size="22" fill="${ink}">USB</text>` +
    `<text x="72" y="116" text-anchor="middle" ${F} font-size="${sub.length > 7 ? 15 : 18}" fill="${ink}">${sub}</text></svg>`;
  return "data:image/svg+xml," + encodeURIComponent(svg);
}
function refreshLink() {
  for (const x of A.link.actions) x.setImage(linkSvg());
  streamDeck.ui.sendToPropertyInspector({ status: linkStatus() }).catch(() => {});
}
function linkSet(on, port) {
  const was = link.on;
  link.on = !!on; link.port = port || "";
  direct.set(link.on, link.port);
  if (was !== link.on) toPage({ t: "resend" });             // (either way: the page sends its pictures again)
  visTell(true);
  refreshAll(); refreshLink();
}
function linkStatus() {
  const d = direct.state();
  return !link.on ? "OFF" : d.alive ? `LINKED: ${d.port}` + (d.face ? "" : " (buttons, keys, knobs; rebuild the FM-1 firmware for LEDs / names / values)")
    : d.connecting ? `LINKING: ${d.port}` : d.open ? `NO ANSWER: ${d.port} (is it the FM-1 with ARBI MPE 1 firmware?)`
    : d.miss < 3 ? `SEARCHING${d.port ? ": " + d.port : ""}` : "NOT FOUND: plugged in? Another program has the port? (the Virtual Arbi MPE page's FM-1 LINK, the editor, FM Buddy, a DAW)";
}
class LinkAction extends SingletonAction {
  manifestId = `${UUID}.link`;
  async onSendToPlugin(ev) {                              // the settings page asks for the ports (and the link's state)
    const p = ev.payload || {};
    if (p.get === "ports") await streamDeck.ui.sendToPropertyInspector({ ports: direct.ports(), status: linkStatus(), port: link.port });
  }
  onWillAppear(ev) { ev.action.setImage(linkSvg()); }
  async onDidReceiveSettings(ev) { const p = ev.payload.settings.port || ""; if (p !== link.port) { linkSet(link.on, p); await streamDeck.settings.setGlobalSettings({ ...link }); } }
  async onKeyDown(ev) {
    linkSet(!link.on, ev.payload.settings.port || link.port);
    await streamDeck.settings.setGlobalSettings({ ...link });
  }
}

const A = { link: new LinkAction(), vis: new VisAction(), preset: new PresetAction(), button: new ButtonAction(), step: new StepAction(), keybed: new KeybedAction(), screen: new ScreenAction(), dial: new DialAction() };
for (const a of Object.values(A)) streamDeck.actions.registerAction(a);

async function each(a, fn) { for (const x of a.actions) { try { await fn(x, await x.getSettings()); } catch {} } }
function refreshLeds() {
  each(A.button, (x, s) => A.button.draw(x, s));
  each(A.keybed, (x, s) => A.keybed.draw(x, s));
}
function refreshImg(id) {
  if (id === "SCREEN") { for (const x of A.screen.actions) x.setImage(state.img.SCREEN); return; }
  if (id === "PRESET") { for (const x of A.preset.actions) A.preset.draw(x); return; }
  if (id.startsWith("VIS")) { each(A.vis, (x, s) => { if ("VIS" + A.vis.mode(s) === id) A.vis.draw(x, s); }); return; }
  each(A.dial, (x, s) => { if (A.dial.role(s) === id) A.dial.draw(x, s); });
}
function refreshAll() {
  if (!live()) { state.knob = {}; delete state.img.PRESET; }       // (the FM-1's or the page's, whichever is the source)
  if (!state.pages) for (const k of Object.keys(state.img)) if (k !== "PRESET") delete state.img[k];   // (page-only pictures)
  refreshLeds();
  each(A.step, (x, s) => A.step.draw(x, s));
  each(A.dial, (x, s) => A.dial.draw(x, s));
  for (const x of A.preset.actions) A.preset.draw(x);
  each(A.vis, (x, s) => A.vis.draw(x, s));
}
streamDeck.connect().then(async () => {
  try { const g = await streamDeck.settings.getGlobalSettings(); if (g && g.on) linkSet(true, g.port || ""); } catch {}
});
