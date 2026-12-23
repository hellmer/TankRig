// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The Tube Screamer in the editor, against the firmware's own code (tests/pedal_page.mjs): its knobs, its meters, in a
// scene, in a preset and on a footswitch; in English; an older firmware shows none of it.
//   node tests/ts_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import path from "node:path";
import { editor, errors, finish, piece, settle } from "./pedal_page.mjs";
const shots = process.argv[2];
const text = (page, q) => page.textContent(q);

try {
  const one = await editor(false, { viewport: { width: 1280, height: 900 } });
  await one.evaluate(() => { setChain([17, 22, 4], [0, 0]); selected = 22; render(); });
  await one.waitForFunction(() => state[0].slice(4, 7).join() === "17,22,4" && state[6][memAt(22)] === 2);
  assert.match(await text(one, "#panel .title"), /Tube Screamer/);
  assert.deepEqual(await one.$$eval("#panel .knob", (l) => l.map((k) => [k.querySelector(".l").textContent, k.querySelector(".v").textContent])),
    [["Drive", "50 %"], ["Tono", "50 %"], ["Nivel", "63 %"], ["Seco · efecto", "0 · 100 %"]]);
  await one.click('.block[data-id="22"] .toggle');
  await one.evaluate(() => { setParam(22, 1, 300); setParam(22, 4, 600); });
  await one.waitForTimeout(150); await one.evaluate(() => { state[22].fill(7); requestDump(); });
  await one.waitForFunction(() => state[22].join() === "1,300,512,640,600");
  if (shots) await one.screenshot({ path: path.join(shots, "tubescreamer.png") });
  console.log("ok   its knobs, there and back, with its meters");

  await one.evaluate(() => sceneCmd(SN.ADD, 0)); await one.waitForFunction(() => state[11][1] === 2);
  await one.evaluate(() => { setParam(22, 0, 0); setParam(22, 2, 44); flush(); sendName("Verde"); storeCmd(SC.PRESET_SAVE, 1); });
  await one.waitForFunction(() => presets[1] === "Verde"); await settle(one);
  await one.evaluate(() => { setParam(22, 2, 900); flush(); storeCmd(SC.PRESET_LOAD, 1); });
  await one.waitForFunction(() => state[11][0] === 0 && state[22].join() === "1,300,512,640,600");
  await one.evaluate(() => sceneCmd(SN.CUR, 1)); await one.waitForFunction(() => state[22].join() === "0,300,44,640,600");
  const b = await piece(one, 1); assert.equal(b.length, 884); assert.equal(b[3], 67);
  console.log("ok   in the scenes and in the preset, which goes to a file whole");

  await one.click('nav [data-tab="switches"]');
  await one.selectOption("#sw0", String(1 << 7 | 22)); await one.waitForTimeout(150);
  await one.evaluate(() => requestDump()); await one.waitForTimeout(400);
  assert.equal(await one.evaluate(() => state[8][0]), 150);
  await one.evaluate(() => { window.lacking = []; const real = tr; window.tr = (t, ...x) => { if (!Object.hasOwn(LANGS.en.texts, t)) lacking.push(t); return real(t, ...x); }; });
  await one.selectOption("#lang", "en"); await one.click('nav [data-tab="chain"]');
  assert.match(await text(one, "#panel .title"), /Tube ScreamerThe TS808, part by part/);
  assert.deepEqual(await one.$$eval("#panel .knob .l", (l) => l.map((k) => k.textContent)), ["Drive", "Tone", "Level", "Dry · wet"]);
  assert.ok(!(await one.evaluate(() => lacking)).some((t) => /TS808/.test(t)));
  if (shots) await one.screenshot({ path: path.join(shots, "tubescreamer-en.png") });
  await one.evaluate(() => { state[22][0] = null; for (let s = 4; s < 12; s++) state[0][s] = 0; showTab("chain"); });
  assert.equal(await one.evaluate(() => /Tube Screamer/.test(document.body.innerText)), false);
  await one.click('nav [data-tab="switches"]');
  assert.equal(await one.evaluate(() => [...document.querySelectorAll("#sw3 option")].some((o) => /Tube Screamer/.test(o.textContent))), false);
  console.log("ok   on a footswitch; in English; with an older firmware there is none of it");
  assert.deepEqual(errors, []);
} finally { await finish(); }
