// SPDX-License-Identifier: GPL-3.0-only
// ARBI MPE 1: web/seq.html (the piano roll) against the firmware's own editor handler (tests/sound_bridge.c with a
// take loaded: `sound_bridge take`). A fake Web MIDI port pipes every SysEx frame to the bridge and its answer back.
// Needs Playwright (Chromium).
//   cc -O1 -w -Ibuild/gen -Ifirmware/src -o build/host/sound_bridge tests/sound_bridge.c -lm
//   node web/test_seq.mjs [path/to/sound_bridge] [screenshot.png]
import { spawn } from "node:child_process";
import { createInterface } from "node:readline";
import { fileURLToPath } from "node:url";
import path from "node:path";
import { createRequire } from "node:module";

const here = path.dirname(fileURLToPath(import.meta.url));
const bridgePath = process.argv[2] || path.join(here, "..", "build", "host", "sound_bridge");
const shot = process.argv[3];
let chromium;
try { ({ chromium } = createRequire(import.meta.url)("playwright")); }
catch { console.log("test_seq: SKIPPED (no playwright)"); process.exit(0); }

const dev = spawn(bridgePath, ["take"], { stdio: ["pipe", "pipe", "inherit"] });
const lines = createInterface({ input: dev.stdout });
const waiting = [];
lines.on("line", (l) => { const w = waiting.shift(); if (w) w(l); });
const toDevice = (hex) => new Promise((res) => { waiting.push(res); dev.stdin.write(hex + "\n"); });

let bad = 0;
const check = (what, ok) => { console.log(`seq.html: ${what.padEnd(84)} ${ok ? "ok" : "FAIL"}`); if (!ok) bad++; };

const browser = await chromium.launch();

const page = await browser.newPage({ viewport: { width: 1680, height: 1150 }, deviceScaleFactor: shot ? 2 : 1 });
const errors = [];
page.on("pageerror", (e) => errors.push(e.message + " " + e.stack));
page.on("console", (m) => { if (m.type() === "error") errors.push(m.text()); });
await page.exposeFunction("__toDevice", async (hex) => {
  const out = await toDevice(hex);
  const frames = (out.match(/../g) || []).join(" ").match(/F0( [0-7][0-9A-F])* F7/g)?.map((f) => f.replace(/ /g, "")) || [];  /* whole bytes */
  await page.evaluate((fs) => fs.forEach((f) => window.__fromDevice(f)), frames);
});
await page.addInitScript(() => {
  const input = { name: "Felucca", state: "connected", onmidimessage: null };
  const output = { name: "Felucca", state: "connected", send: (b) => window.__toDevice(Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("").toUpperCase()) };
  window.__fromDevice = (hex) => { const d = new Uint8Array(hex.match(/../g).map((h) => parseInt(h, 16))); input.onmidimessage && input.onmidimessage({ data: d }); };
  navigator.requestMIDIAccess = async () => ({ inputs: new Map([["i", input]]), outputs: new Map([["o", output]]), onstatechange: null });
});
await page.goto("file://" + path.join(here, "seq.html"));
await page.click("#btnConn");
await page.waitForFunction(() => document.getElementById("cover").hidden, null, { timeout: 30000 });
await page.waitForFunction(() => S.notes.length === 12);
const ev = (f) => page.evaluate(f);
const fromDevice = async () => { await ev("readAll()"); return ev("S.notes.map((r) => ({...r}))"); };

check("connects: the FM-1's take, 12 notes, 8 bars, MPE ON", (await page.textContent("#size")).includes("12 / 192 · 8 BARS") && (await page.textContent("#mpe")).startsWith("MPE ON"));
check("the roll draws each note (a bar with its gradient, the GLIDE line on the bent ones)", (await page.$$eval("#roll path", (p) => p.length)) >= 14);

// pick note 1 (C4 at bar 1) in the roll
const pt = await ev(`(() => { const r = S.notes[0], s = document.getElementById("roll"), b = s.getBoundingClientRect(), vb = s.viewBox.baseVal;
  return [b.left + (L.X(r.start) + 8) * b.width / vb.width, b.top + (L.Y(r.note) + L.rh / 2) * b.height / vb.height]; })()`);
await page.mouse.click(pt[0], pt[1]);
check("a click picks the note: NOTE 1 · C4 · BAR 1, its cards", (await page.textContent("#nTitle")) === "NOTE 1 · C4 · BAR 1" && (await page.textContent("#cards .k .v")) === "C4");

// PITCH up two by the wheel, STRIKE by a drag
await page.hover("#cards .k:nth-child(1)");
await page.keyboard.down("Shift"); await page.mouse.wheel(0, -100); await page.mouse.wheel(0, -100); await page.keyboard.up("Shift");   // (Shift + wheel: plain wheel scrolls the page)
await page.waitForTimeout(300);
let d = await fromDevice();
check("PITCH +2 on its card: the FM-1's note is D4", d[0].note === 62);

// PRESS: a sweep across the lane sets the points it passes
const lane = await page.$("#lnPress"); await lane.scrollIntoViewIfNeeded(); const lb = await lane.boundingBox();   // (below the roll and its lane)
await page.mouse.move(lb.x + lb.width * 0.06, lb.y + lb.height * 0.35); await page.mouse.down();
await page.mouse.move(lb.x + lb.width * 0.5, lb.y + lb.height * 0.35, { steps: 8 }); await page.mouse.up();
await page.waitForTimeout(300);
d = await fromDevice();
check("PRESS swept: the FM-1's points 0..7 high and level, the rest as recorded", d[0].press[0] > 80 && d[0].press[0] === d[0].press[6] && d[0].press[12] === 70);

// add a note (double-click on an empty spot), then Delete it
await page.evaluate(() => document.getElementById("roll").scrollIntoView({ block: "center" })); await page.waitForTimeout(100);
const before = (await fromDevice()).length;
const em = await ev(`(() => { const s = document.getElementById("roll"), b = s.getBoundingClientRect(), vb = s.viewBox.baseVal;
  return [b.left + L.X(60 * 8 + 2) * b.width / vb.width, b.top + (L.Y(L.hi - 1) + 2) * b.height / vb.height]; })()`);
await page.mouse.dblclick(em[0], em[1]);
await page.waitForTimeout(300);
d = await fromDevice();
check("double-click adds a note on the FM-1 (on the 1/16 grid, 4 steps long)", d.length === before + 1 && d.at(-1).start === 60 * 8 && d.at(-1).len === 32);
await ev("S.sel = S.notes.length - 1");
await page.keyboard.press("Delete");
await page.waitForTimeout(300);
check("Delete removes the picked note on the FM-1", (await fromDevice()).length === before);

// the tools: DRAW paints a note with the brush, GLIDE joins two notes into one gliding finger, ERASE, UNDO
const at = (t, n) => ev(`(() => { const s = document.getElementById("roll"), b = s.getBoundingClientRect(), vb = s.viewBox.baseVal;
  return [b.left + L.X(${t}) * b.width / vb.width, b.top + (L.Y(${n}) + L.rh / 2) * b.height / vb.height]; })()`);
const free = await ev(`(() => { const busy = (t, n) => S.notes.some((r) => r.note === n && t >= r.start - 8 && t <= r.start + r.len + 8);
  for (let n = L.hi - 1; n > L.lo + 4; n--) if (!busy(16, n) && !busy(48, n - 3) && !busy(40, n - 3)) return n; return -1; })()`);
const n1 = (await fromDevice()).length;
await page.keyboard.press("d");
let p1 = await at(2 * 8 + 2, free), p2 = await at(5 * 8 - 2, free);
await page.mouse.move(p1[0], p1[1]); await page.mouse.down(); await page.mouse.move(p2[0], p2[1], { steps: 4 }); await page.mouse.up();
p1 = await at(6 * 8 + 2, free - 3); await page.mouse.click(p1[0], p1[1]);
await page.waitForTimeout(400);
d = await fromDevice();
const a1 = d.find((r) => r.note === free && r.start === 16), b1 = d.find((r) => r.note === free - 3 && r.start === 48);
check("DRAW paints notes on the FM-1 (the brush's STRIKE, the drag's length)", d.length === n1 + 2 && a1 && a1.len === 24 && a1.strike === 70 && b1);
await page.keyboard.press("g");
p1 = await at(3 * 8, free); p2 = await at(6 * 8 + 4, free - 3);
await page.mouse.move(p1[0], p1[1]); await page.mouse.down(); await page.mouse.move(p2[0], p2[1], { steps: 5 }); await page.mouse.up();
await page.waitForTimeout(400);
d = await fromDevice();
const semis = await ev("S.semis"), m1 = d.find((r) => r.note === free && r.start === 16);
check(`GLIDE (CONNECT): both notes stay, the first ends where the second starts, bending down 3 (range ±${semis})`, d.length === n1 + 2 && m1 &&
  m1.len === 32 && Math.abs(m1.bend[15] * semis / 8192 + 3) < 0.05 && m1.bend[0] === 0 && d.some((r) => r.note === free - 3 && r.start === 48));
// the connector follows the next note: its pitch moves, or its own first glide value changes
const follow = async (code) => { await ev(`(async () => { const bi = S.notes.findIndex((r) => r.note === ${free - 3} + (window.__dn || 0) && r.start === 48);
  snapshot(); const b = S.notes[bi]; ${code}; putLater(bi); await putNow(); drawAll(); })()`); await page.waitForTimeout(400); return fromDevice(); };
d = await follow("b.note += 1; window.__dn = 1");
let mf = d.find((r) => r.note === free && r.start === 16);
check("CONNECT follows: the next note moved up 1, the glide now lands 2 down", mf && mf.len === 32 && Math.abs(mf.bend[15] * semis / 8192 + 2) < 0.05 && mf.bend[0] === 0);
d = await follow("b.bend[0] = Math.round(0.5 * 8192 / S.semis)");
mf = d.find((r) => r.note === free && r.start === 16);
check("CONNECT follows: the next note starts bent +0.5, the glide lands there (1.5 down)", mf && Math.abs(mf.bend[15] * semis / 8192 + 1.5) < 0.05);
d = await follow("b.start += 8");
mf = d.find((r) => r.note === free && r.start === 16);
check("CONNECT follows: the next note moved later, the first note stretches to it", mf && mf.len === 40 && Math.abs(mf.bend[15] * semis / 8192 + 1.5) < 0.05 && mf.bend.slice(0, 10).every((v) => v === 0) && mf.bend[12] < mf.bend[11]);
for (let k = 0; k < 3; k++) { await page.keyboard.press("Control+z"); await page.waitForTimeout(800); }
await ev("window.__dn = 0");
d = await fromDevice();
check("UNDO three times: the connector as first drawn", d.some((r) => r.note === free && r.start === 16 && r.len === 32 && Math.abs(r.bend[15] * semis / 8192 + 3) < 0.05));
await page.keyboard.press("e");
p1 = await at(3 * 8, free); await page.mouse.click(p1[0], p1[1]);
await page.waitForTimeout(300);
check("ERASE deletes the note clicked", (await fromDevice()).length === n1 + 1);
await page.keyboard.press("Control+z"); await page.waitForTimeout(800);
await page.keyboard.press("Control+z"); await page.waitForTimeout(800);
d = await fromDevice();
check("UNDO twice: the first note back as it was painted", d.length === n1 + 2 && d.some((r) => r.note === free && r.start === 16 && r.len === 24 && r.bend[15] === 0));
// MERGE (its own button): the note and the next one picked become one finger; the pens draw a gesture right on a note
const nxt = await ev(`(() => { const i = S.notes.findIndex((r) => r.note === ${free} && r.start === 16), j = nextNote(i); S.picks = new Set([i, j]); S.sel = i; drawAll(); return [S.notes[j].note, S.notes[j].start]; })()`);
await page.click("#btnMerge");
await page.waitForTimeout(400);
d = await fromDevice();
const m2 = d.find((r) => r.note === free && r.start === 16);
check(`MERGE: the 2 picked notes are one finger (${nxt[1]} ticks on, bending ${nxt[0] - free})`, d.length === n1 + 1 && m2 &&
  m2.bend.some((v) => Math.abs(v * semis / 8192 - (nxt[0] - free)) < 0.6) && !d.some((r) => r.note === nxt[0] && r.start === nxt[1]));
await page.keyboard.press("p");
const pa = await at(16, free), pb = await at(16 + m2.len - 1, free);
const top = await ev("penBand(S.notes[S.sel]).y0"), bb = await page.$("#roll").then((e) => e.boundingBox()), vbh = await ev("document.getElementById('roll').viewBox.baseVal.height");
const ytop = bb.y + (top + 1) * bb.height / vbh;
await page.mouse.move(pa[0], ytop); await page.mouse.down(); await page.mouse.move(pb[0], ytop, { steps: 12 }); await page.mouse.up();
await page.waitForTimeout(400);
d = await fromDevice();
const m3 = d.find((r) => r.note === free && r.start === 16);
check("PRESS PEN: a stroke along the band's top sets the note's PRESS high on the FM-1", m3 && m3.press.every((v) => v >= 120));
await page.keyboard.press("b");
const yUp = bb.y + (await ev(`L.Y(${free} + 2) + L.rh / 2`)) * bb.height / vbh;
await page.mouse.move(pa[0], yUp); await page.mouse.down(); await page.mouse.move(pb[0], yUp, { steps: 12 }); await page.mouse.up();
await page.waitForTimeout(400);
d = await fromDevice();
const m4 = d.find((r) => r.note === free && r.start === 16);
check("GLIDE PEN: a line two rows up bends the whole note +2 semitones", m4 && m4.bend.every((v) => Math.abs(v * semis / 8192 - 2) < 0.6));
await page.keyboard.press("v");

// QUANTISE: the picked notes on the QUANT grid; a glide connector stays joined
await ev(`(async () => { await setHead(S.bars, 2, S.mode); await putNow(); await readAll();
  const mk = (start, len, note) => ({ start, len, note, strike: 90, lift: 60, plain: 0, bend: Array(16).fill(0), press: Array(16).fill(90), slide: Array(16).fill(64) });
  S.notes.push(mk(203, 40, ${free}), mk(243, 20, ${free} - 2)); const a = S.notes.length - 2;
  await sendPut(a); await sendPut(a + 1); glideInto(a, a + 1); await putNow();
  S.picks = new Set([a, a + 1]); S.sel = a; await new Promise((r) => setTimeout(r, 300)); })()`);
await page.keyboard.press("q");
await page.waitForTimeout(900);
d = await fromDevice();
const qa = d.find((r) => r.note === free && r.start === 200), qb = d.find((r) => r.note === free - 2 && r.start === 240);
check("QUANTISE (Q): both picked notes on the 1/16 grid, the glide still lands where the next note starts",
  qa && qb && qa.start + qa.len === 240 && Math.abs(qa.bend[15] * semis / 8192 + 2) < 0.05 && (await page.inputValue("#qGrid")) === "2");
// a glide transition picked on its own (click the yellow line): SMOOTH reshapes only it, VIBRATO wiggles it, the ends stay
{
  await ev("S.zoom = 1; scrollTo(192); S.sel = -1; S.picks.clear(); drawAll()");
  await page.keyboard.press("v");
  await page.evaluate(() => document.getElementById("roll").scrollIntoView({ block: "center" }));
  const gp = await ev(`(() => { const i = S.notes.findIndex((r) => r.note === ${free} && r.start === 200), r = S.notes[i], [k0, k1] = ramps(r)[0], k = (k0 + k1) / 2;
    const s = document.getElementById("roll"), b = s.getBoundingClientRect(), vb = s.viewBox.baseVal, bend = interp(r.bend, k / 15);
    return [b.left + L.X(r.start + r.len * k / 15) * b.width / vb.width, b.top + (L.Y(r.note) + L.rh / 2 - bend * S.semis / 8192 * L.rh) * b.height / vb.height, k0, k1, i, [...r.bend]]; })()`);
  await page.mouse.click(gp[0], gp[1]); await page.waitForTimeout(200);
  const picked = await ev("!!S.gsel && !document.getElementById('gpanel').hidden");
  await page.click('[data-gshape="1"]'); await page.waitForTimeout(600);
  let g = (await fromDevice()).find((r) => r.note === free && r.start === 200);
  const k0 = gp[2], k1 = gp[3], old = gp[5];
  const smooth = g && g.bend[k0] === old[k0] && g.bend[k1] === old[k1] && g.bend.slice(0, k0 + 1).every((v, k) => v === old[k]) &&
    Math.abs(g.bend[k0 + 1] - old[k0]) < Math.abs(old[k0 + 1] - old[k0]);
  check(`a glide picked alone (points ${k0}..${k1}); SMOOTH: it starts gently, its ends and the rest of the note unchanged`, picked && smooth);
  await ev("S.gsel = { r: S.notes.find((r) => r.note === " + free + " && r.start === 200), k0: 8, k1: 15 }; drawAll()");
  await page.selectOption("#gVib", "0.5"); await page.waitForTimeout(600);
  g = (await fromDevice()).find((r) => r.note === free && r.start === 200);
  const dirs = g.bend.slice(8).map((v, k, a) => k ? Math.sign(v - a[k - 1]) : 0).filter((x) => x);
  check("VIBRATO 0.5 st on the glide: it wiggles (goes both ways) and still lands where it did", new Set(dirs).size === 2 && g.bend[15] === old[15]);
  await page.keyboard.press("Escape");
  await ev("S.zoom = 3; scrollTo(0); drawAll()");
}
// Space: PLAY / STOP on the FM-1 (TAKE op 8); the wheel scrolls the page, Shift + wheel moves the view; the QUANTISE grid
await page.keyboard.press(" "); await page.waitForTimeout(700);
const playing = await ev("S.flags & 8");
await page.keyboard.press(" "); await page.waitForTimeout(700);
check("Space plays, Space again stops (the FM-1's transport)", playing && !(await ev("S.flags & 8")));
{
  await ev("S.zoom = 1; scrollTo(0); drawAll()");
  const rb = await (await page.$("#roll")).boundingBox(), t0 = await ev("S.t0"), y0 = await ev("scrollY");
  await page.mouse.move(rb.x + rb.width / 2, rb.y + rb.height / 2);
  await page.mouse.wheel(0, 300); await page.waitForTimeout(300);
  const y1 = await ev("scrollY"), t1 = await ev("S.t0");
  await page.evaluate(() => document.getElementById("roll").scrollIntoView({ block: "center" }));
  const rb2 = await (await page.$("#roll")).boundingBox(); await page.mouse.move(rb2.x + rb2.width / 2, rb2.y + rb2.height / 2);
  await page.keyboard.down("Shift"); await page.mouse.wheel(0, 120); await page.keyboard.up("Shift"); await page.waitForTimeout(300);
  check("the wheel over the roll scrolls the page; Shift + wheel moves the view", y1 > y0 && t1 === t0 && (await ev("S.t0")) !== t1);
  await ev("S.zoom = 3; scrollTo(0); drawAll()");
}
await page.selectOption("#qGrid", "3"); await page.waitForTimeout(400);
check("QUANTISE TO 1/8: the take's QUANT on the FM-1, the LENGTH list in steps", (await ev("S.quant")) === 3 &&
  (await page.$eval("#selLen", (s) => [...s.options].map((o) => o.textContent))).includes("256 steps · 16 bars"));
// STRIKE lane: Ctrl+A picks all, a picked bar dragged up moves every note's STRIKE by the same amount
{
  await ev("S.vlane = 0; S.zoom = 3; scrollTo(0); drawAll()");
  await page.evaluate(() => document.getElementById("roll").blur && document.body.focus());
  await page.keyboard.press("Control+a"); await page.waitForTimeout(200);
  const before = await fromDevice();
  const vel = await page.$("#vel"); await vel.scrollIntoViewIfNeeded();
  const p0 = await ev(`(() => { const s = document.getElementById("vel"), b = s.getBoundingClientRect(), vb = s.viewBox.baseVal;
    const i = S.notes.findIndex((r) => r.start <= L.t1 && r.strike > 30 && r.strike < 90);
    return [b.left + L.X(S.notes[i].start) * b.width / vb.width, b.top + (VL.y1 - S.notes[i].strike / 127 * (VL.y1 - VL.y0)) * b.height / vb.height, b.height / vb.height]; })()`);
  await page.mouse.move(p0[0], p0[1]); await page.mouse.down();
  await page.mouse.move(p0[0], p0[1] - 10 / 127 * 96 * p0[2], { steps: 4 }); await page.mouse.up();
  await page.waitForTimeout(700);
  const after = await fromDevice(), dv = before.map((r, i) => after[i].strike - r.strike);
  check("STRIKE lane: all picked, a bar dragged up: every note +10 from its own STRIKE (relative)", dv.every((v, i) => v === Math.min(10, 127 - before[i].strike)) && dv.some((v) => v === 10));
  await ev("S.picks.clear(); S.sel = -1; drawAll()");
}
// LENGTH, SAVE, a change, REVERT
await page.selectOption("#selLen", "4");
await page.waitForTimeout(200);
check("LENGTH 4 bars: the FM-1's take is 4 bars", (await ev("S.bars")) === 4);
const nSaved = (await fromDevice()).length;
await page.click("#btnSave");
await page.waitForFunction(() => /Take saved/.test(document.getElementById("toast").textContent));
check("SAVE TAKE: saved on the FM-1", (await page.textContent("#saved")) === "SAVED");
await ev("delNote(0)");
await page.waitForTimeout(200);
check("a change after it: CHANGED", (await page.textContent("#saved")) === "CHANGED" && (await ev("S.notes.length")) === nSaved - 1);
await page.click("#btnRevert");
await page.waitForFunction(() => /saved take is back/.test(document.getElementById("toast").textContent));
d = await fromDevice();
check("REVERT: the saved take back (its notes, 4 bars, the edited PITCH)", d.length === nSaved && (await ev("S.bars")) === 4 && d.some((r) => r.note === 62 && r.start === 0));
check("no errors in the page", errors.length === 0);
if (errors.length) console.log(errors.join("\n"));
if (shot) {
  await page.selectOption("#selLen", "8"); await ev("S.sel = 1; S.zoom = 2; scrollTo(0); drawAll()");
  await page.waitForTimeout(300);
  await page.screenshot({ path: shot });
}
await browser.close();
dev.kill();
console.log(bad ? "SEQ PAGE TEST FAILED" : "seq.html tests passed");
process.exit(bad ? 1 : 0);
