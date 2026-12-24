// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The compressor in the editor, against the firmware's own code (tests/pedal_page.mjs): added from the list, its knobs, its
// meters, on a footswitch, in a scene and in a preset; in English; an older firmware shows none of it.
//   node tests/comp_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import path from "node:path";
import { editor, errors, finish, piece, settle } from "./pedal_page.mjs";
const shots = process.argv[2];
const text = (page, q) => page.textContent(q);

try {
  const one = await editor(false, { viewport: { width: 1280, height: 900 } });
  await one.evaluate(() => { setChain([17, 18, 4], [0, 0]); });
  await one.waitForTimeout(200);
  await one.evaluate(() => { setChain([17, 21, 18, 4], [0, 0]); selected = 21; render(); });
  await one.waitForFunction(() => state[6][ST.MEM_B] !== undefined && state[0].slice(4, 8).join() === "17,21,18,4");
  assert.match(await text(one, "#panel .title"), /Compresor/);
  assert.deepEqual(await one.$$eval("#panel .knob", (l) => l.map((k) => [k.querySelector(".l").textContent, k.querySelector(".v").textContent])),
    [["Umbral", "-30 dBFS"], ["Ratio", "4.0:1"], ["Ataque", "10.0 ms"], ["Recuperación", "200 ms"], ["Nivel", "+8.0 dB"]]);
  await one.click('.block[data-id="21"] .toggle');
  await one.evaluate(() => { setParam(21, 1, 300); setParam(21, 5, 600); });
  await one.waitForTimeout(150); await one.evaluate(() => { state[21].fill(7); requestDump(); });
  await one.waitForFunction(() => state[21].join() === "1,300,387,665,512,600");
  await one.waitForFunction(() => state[6][memAt(21)] === 1);
  assert.equal(await one.evaluate(() => new Set(BLOCK_IDS.flatMap((b) => [cpuAt(b), memAt(b)])).size), 28);
  console.log("ok   added, its knobs in their units, there and back, with its meters");

  // -12 dBFS in, -9 out with the level at +13.5: it takes 10.5 off
  await one.evaluate(() => { const d = new Array(VIEW_LEN).fill(0); d[96] = 112; d[97] = 116; d[98] = 100; window.feed = setInterval(() => gotView({ block: 21, d }), 100); });
  await one.evaluate(() => { const real = CanvasRenderingContext2D.prototype.fillText; window.said = ""; CanvasRenderingContext2D.prototype.fillText = function (t, ...x) { if (/comprime/.test(t)) said = t; return real.call(this, t, ...x); }; });
  await one.waitForFunction(() => /comprime 10 dB · umbral -35 dB/.test(said));
  if (shots) await one.screenshot({ path: path.join(shots, "compresor.png") });
  console.log("ok   the meter says how much it takes off");

  await one.evaluate(() => sceneCmd(SN.ADD, 0)); await one.waitForFunction(() => state[11][1] === 2);
  await one.evaluate(() => { setParam(21, 0, 0); setParam(21, 4, 44); flush(); sendName("Sustain"); storeCmd(SC.PRESET_SAVE, 1); });
  await one.waitForFunction(() => presets[1] === "Sustain"); await settle(one);
  await one.evaluate(() => { setParam(21, 4, 900); flush(); storeCmd(SC.PRESET_LOAD, 1); });
  await one.waitForFunction(() => state[11][0] === 0 && state[21].join() === "1,300,387,665,512,600");
  await one.evaluate(() => sceneCmd(SN.CUR, 1)); await one.waitForFunction(() => state[21].join() === "0,300,387,665,44,600");
  const b = await piece(one, 1); assert.equal(b.length, 936); assert.equal(b[3], 69);
  console.log("ok   in the scenes and in the preset, which goes to a file whole");

  await one.click('nav [data-tab="switches"]');
  await one.selectOption("#sw0", String(1 << 7 | 21)); await one.waitForTimeout(150);
  await one.evaluate(() => requestDump()); await one.waitForTimeout(400);
  assert.equal(await one.evaluate(() => state[8][0]), 149);
  await one.evaluate(() => { window.lacking = []; const real = tr; window.tr = (t, ...x) => { if (!Object.hasOwn(LANGS.en.texts, t)) lacking.push(t); return real(t, ...x); }; });
  await one.selectOption("#lang", "en"); await one.click('nav [data-tab="chain"]');
  assert.match(await text(one, "#panel .title"), /CompressorEven notes, more sustain/);
  assert.deepEqual(await one.$$eval("#panel .knob .l", (l) => l.map((k) => k.textContent)), ["Threshold", "Ratio", "Attack", "Recovery", "Level"]);
  await one.waitForTimeout(300);
  assert.ok(!(await one.evaluate(() => lacking)).some((t) => /ompr|taque|sustain/.test(t)));
  if (shots) await one.screenshot({ path: path.join(shots, "compresor-en.png") });
  await one.click('nav [data-tab="switches"]');
  await one.evaluate(() => { clearInterval(feed); state[21][0] = null; for (let s = 4; s < 12; s++) state[0][s] = 0; showTab("chain"); });
  assert.equal(await one.evaluate(() => /Compressor/.test(document.body.innerText)), false);
  await one.click('nav [data-tab="switches"]');
  assert.equal(await one.evaluate(() => [...document.querySelectorAll("#sw3 option")].some((o) => /Compressor/.test(o.textContent))), false);
  console.log("ok   on a footswitch; in English; with an older firmware there is none of it");
  assert.deepEqual(errors, []);
} finally { await finish(); }
