// SPDX-License-Identifier: GPL-3.0-only
// ARBI MPE 1: web/sound.html against the firmware's own editor handler (tests/sound_bridge.c, built from the real C
// sources with a RAM flash). A fake Web MIDI port in the page pipes every SysEx frame to the bridge process and its
// answer back, so the page talks to the same code the FM-1 runs. Needs Playwright (Chromium).
//   cc -O1 -w -Ibuild/gen -Ifirmware/src -o build/host/sound_bridge tests/sound_bridge.c -lm
//   node web/test_sound.mjs [path/to/sound_bridge]
import { spawn } from "node:child_process";
import { createInterface } from "node:readline";
import { fileURLToPath } from "node:url";
import path from "node:path";
import { createRequire } from "node:module";

const here = path.dirname(fileURLToPath(import.meta.url));
const bridgePath = process.argv[2] || path.join(here, "..", "build", "host", "sound_bridge");
let chromium;
try { ({ chromium } = createRequire(import.meta.url)("playwright")); }
catch { console.log("test_sound: SKIPPED (no playwright)"); process.exit(0); }

const dev = spawn(bridgePath, [], { stdio: ["pipe", "pipe", "inherit"] });
const lines = createInterface({ input: dev.stdout });
const waiting = [];
lines.on("line", (l) => { const w = waiting.shift(); if (w) w(l); });
const toDevice = (hex) => new Promise((res) => { waiting.push(res); dev.stdin.write(hex + "\n"); });

let bad = 0;
const check = (what, ok) => { console.log(`sound.html: ${what.padEnd(84)} ${ok ? "ok" : "FAIL"}`); if (!ok) bad++; };

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1680, height: 1100 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.message));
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
await page.goto("file://" + path.join(here, "sound.html"));
await page.click("#btnConn");
await page.waitForFunction(() => document.getElementById("sname").textContent === "HAZE PAD", null, { timeout: 30000 });
const txt = (sel) => page.textContent(sel);

check("connects to the firmware's handler: HAZE PAD (M1 9), factory", (await txt("#sinfo")).startsWith("M1 09 · factory"));
const tabs = await page.$$eval("#etabs span", (s) => s.map((x) => x.textContent));
check("the browser lists M1 first, then the engines this build has, USER last", tabs[0] === "M1" && tabs.at(-1) === "USER" && !tabs.includes("-"));
check("the oscillator cards are M1's (SHAPE .. COLOR, from DESC)", (await page.$$eval("#oscK .l", (s) => s.map((x) => x.textContent))).join() === "SHAPE,MORPH,DETUNE,SUB,WIDTH,FOLD,NOISE,COLOR");
const shape0 = await txt("#oscK .k .v");

// an edit: SHAPE dragged up, then SAVE IN PLACE
const k = await page.$("#oscK .k"); const bb = await k.boundingBox();
await page.mouse.move(bb.x + bb.width / 2, bb.y + bb.height / 2); await page.mouse.down();
await page.mouse.move(bb.x + bb.width / 2, bb.y - 30, { steps: 4 }); await page.mouse.up();
await page.waitForTimeout(300);
const shape1 = await txt("#oscK .k .v");
check("dragging SHAPE changes it (the device's clamped value comes back)", shape1 !== shape0 && (await txt("#sdirty")).includes("changed"));
await page.click("#gtabs span:nth-child(4)");                       // PRESS
await page.selectOption("#gshape", "HARD");
await page.waitForTimeout(200);
await page.click("#btnSave");
await page.waitForFunction(() => /Saved into HAZE PAD/.test(document.getElementById("toast").textContent), null, { timeout: 10000 });
check("SAVE IN PLACE: saved into HAZE PAD (M1 09), EDITED", (await txt("#sinfo")).includes("EDITED") && (await page.$$eval("#plist b", (b) => b.length)) === 1);

// away and back: the saved sound comes back from the firmware's store
await page.click("#plist div:nth-child(3)");
await page.waitForFunction(() => document.getElementById("sname").textContent === "FAT SAW");
await page.click("#plist div:nth-child(10)");
await page.waitForFunction(() => document.getElementById("sname").textContent === "HAZE PAD");
await page.click("#gtabs span:nth-child(4)");
check("load another sound and back: SHAPE as saved, PRESS curve HARD (its own)", (await txt("#oscK .k .v")) === shape1 && (await page.$eval("#gshape", (s) => s.value)) === "HARD");

// REVERT drops an unsaved edit
await page.hover("#oscK .k"); await page.mouse.wheel(0, -100); await page.waitForTimeout(200);
await page.click("#btnRevert"); await page.waitForTimeout(400);
check("REVERT: the unsaved edit gone, the saved value back", (await txt("#oscK .k .v")) === shape1);

// BACK TO FACTORY (two clicks)
await page.click("#btnForget"); await page.click("#btnForget");
await page.waitForFunction(() => /Factory sound again/.test(document.getElementById("toast").textContent), null, { timeout: 10000 });
check("BACK TO FACTORY: the factory SHAPE, no EDITED badge", (await txt("#oscK .k .v")) === shape0 && (await page.$$eval("#plist b", (b) => b.length)) === 0);

// M1's OSC 3 (ARBI): its four cards on an M1 sound, the firmware's names, a sound that uses it, gone on ANALOG
check("OSC 3: M1 shows its cards WAVE TUNE FINE LEVEL (the firmware's descriptors)", !(await page.$eval("#osc3", (e) => e.hidden)) &&
  (await page.$$eval("#osc3K .l", (s) => s.map((x) => x.textContent))).join() === "WAVE,TUNE,FINE,LEVEL" &&
  (await page.$$eval("#osc3K select option", (o) => o.map((x) => x.textContent))).join() === "SAW,SQR,TRI,SIN");
await page.waitForTimeout(600);                  // (BACK TO FACTORY's reload settled)
const lv0 = await txt("#osc3K .k:nth-child(4) .v");
await page.hover("#osc3K .k:nth-child(4)"); await page.mouse.wheel(0, -100); await page.waitForTimeout(300);
const lv1 = await txt("#osc3K .k:nth-child(4) .v");
check(`OSC 3: LEVEL turns on the device (${lv0} -> ${lv1})`, lv1 !== lv0 && (await txt("#sdirty")).includes("changed"));
await page.click("#btnRevert"); await page.waitForTimeout(400);
await page.click("#plist div:nth-child(29)");
await page.waitForFunction(() => document.getElementById("sname").textContent === "CLASSIC SAW");
check("OSC 3: CLASSIC SAW (an Equator2-style sound with a third layer) loads its LEVEL", !/^0/.test(await txt("#osc3K .k:nth-child(4) .v")));
await page.click("#etabs span:nth-child(2)");
await page.click("#plist div:first-child");
await page.waitForFunction(() => document.getElementById("sname").textContent === "SAW LEAD");
check("OSC 3: hidden on an ANALOG sound", await page.$eval("#osc3", (e) => e.hidden));

// a user preset is saved into its own slot
await page.click("#etabs span:last-child");
await page.click("#plist div:first-child");
await page.waitForFunction(() => document.getElementById("sname").textContent === "MY GLASS");
await page.hover("#oscK .k:nth-child(2)"); await page.mouse.wheel(0, -100); await page.waitForTimeout(200);
await page.click("#btnSave");
await page.waitForFunction(() => /Saved into MY GLASS \(U01\)/.test(document.getElementById("toast").textContent), null, { timeout: 10000 });
check("a user preset: SAVE IN PLACE rewrites U01 (MY GLASS), no new slot", (await page.$$eval("#plist div", (d) => d.length)) === 1);

// the graphics are there
const counts = await page.evaluate(() => ["osc", "flt", "env", "lfo", "gbig"].map((id) => document.getElementById(id).childElementCount));
check("every section draws its picture (oscillator, filter, ADSR, LFO, gesture curve)", counts.every((n) => n > 5));
check("no script errors", errors.length === 0);
if (errors.length) console.log(errors.slice(0, 5));
await page.screenshot({ path: path.join(here, "..", "build", "host", "sound_editor.png"), fullPage: true }).catch(() => {});
await browser.close();
dev.stdin.end();
console.log(bad ? "SOUND EDITOR PAGE TEST FAILED" : "sound editor page test passed");
process.exit(bad ? 1 : 0);
