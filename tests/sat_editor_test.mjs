// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The saturation in the editor, against the firmware's own code (tests/pedal_page.mjs): its kinds, knobs and range, its meters, in a
// scene, in a preset, on a footswitch and on one of the pedal's knobs; in English; an older firmware shows none of it.
//   node tests/sat_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import path from "node:path";
import { editor, errors, finish, piece, settle } from "./pedal_page.mjs";
const shots = process.argv[2];
const text = (page, q) => page.textContent(q);

try {
  const one = await editor(false, { viewport: { width: 1280, height: 900 } });
  await one.evaluate(() => { setChain([17, 23, 4], [0, 0]); selected = 23; render(); });
  await one.waitForFunction(() => state[0].slice(4, 7).join() === "17,23,4" && state[6][memAt(23)] === 2);
  assert.match(await text(one, "#panel .title"), /Saturación/);
  assert.deepEqual(await one.$$eval("#panel .knob", (l) => l.map((k) => [k.querySelector(".l").textContent, k.querySelector(".v").textContent])),
    [["Drive", "+12.0 dB"], ["Tono", "plano"], ["Nivel", "+0.0 dB"], ["Seco · efecto", "0 · 100 %"],
     ["Desde (paso alto)", "sin límite"], ["Hasta (paso bajo)", "sin límite"]]);
  await one.click('.block[data-id="23"] .toggle');
  const kinds = ["Cinta", "Triodo", "Pentodo", "Transformador", "Transistor"];
  assert.deepEqual(await one.$$eval("#panel .choice button", (l) => l.map((b) => b.textContent)), kinds);
  for (const k of [4, 3, 2, 1]) {
    await one.click(`#panel .choice button:text-is("${kinds[k]}")`); await one.waitForTimeout(100);
    assert.equal(await text(one, "#panel .choice button.on"), kinds[k]);
    await one.evaluate(() => { state[23][5] = 9; requestDump(); }); await one.waitForFunction((v) => state[23][5] === v, k);
  }
  assert.match(await text(one, "#panel .choice p"), /Armónicos pares/);
  await one.evaluate(() => { setParam(23, 1, 300); setParam(23, 2, 900); setParam(23, 4, 600); setParam(23, 6, 512); setParam(23, 7, 600); });
  await one.waitForTimeout(150); await one.evaluate(() => { state[23].fill(3); requestDump(); });
  await one.waitForFunction(() => state[23].join() === "1,300,900,640,600,1,512,600");
  assert.deepEqual(await one.$$eval("#panel .knob .v", (l) => l.slice(4).map((k) => k.textContent)), ["388 Hz", "2.6 kHz"]);
  if (shots) await one.screenshot({ path: path.join(shots, "saturacion.png") });
  console.log("ok   its five kinds, its knobs and its range, there and back, with its meters");

  await one.evaluate(() => sceneCmd(SN.ADD, 0)); await one.waitForFunction(() => state[11][1] === 2);
  await one.evaluate(() => { setParam(23, 5, 3); setParam(23, 2, 44); setParam(23, 6, 222); flush(); sendNow(12, 2, 23 << 5 | 5); sendName("Cinta"); storeCmd(SC.PRESET_SAVE, 1); });
  await one.waitForFunction(() => presets[1] === "Cinta"); await settle(one);
  await one.evaluate(() => { setParam(23, 5, 4); setParam(23, 7, 1023); flush(); sendNow(12, 2, 0); storeCmd(SC.PRESET_LOAD, 1); });
  await one.waitForFunction(() => state[11][0] === 0 && state[23].join() === "1,300,900,640,600,1,512,600" && state[12][2] === (23 << 5 | 5));
  await one.evaluate(() => sceneCmd(SN.CUR, 1)); await one.waitForFunction(() => state[23].join() === "1,300,44,640,600,3,222,600");
  const b = await piece(one, 1); assert.equal(b.length, 936); assert.equal(b[3], 69);
  console.log("ok   in the scenes, on a knob and in the preset, which goes to a file whole");

  await one.evaluate(() => { showTab("knobs"); }); await one.waitForTimeout(100);
  assert.match(await one.evaluate(() => document.querySelector("main").innerText), /Transformador/);
  await one.click('nav [data-tab="switches"]');
  await one.selectOption("#sw0", String(1 << 7 | 23)); await one.waitForTimeout(150);
  await one.evaluate(() => requestDump()); await one.waitForTimeout(400);
  assert.equal(await one.evaluate(() => state[8][0]), 151);
  await one.evaluate(() => { window.lacking = []; const real = tr; window.tr = (t, ...x) => { if (!Object.hasOwn(LANGS.en.texts, t)) lacking.push(t); return real(t, ...x); }; });
  await one.selectOption("#lang", "en"); await one.click('nav [data-tab="chain"]');
  assert.match(await text(one, "#panel .title"), /SaturationTape, tubes and others/);
  assert.deepEqual(await one.$$eval("#panel .choice button", (l) => l.map((k) => k.textContent)), ["Tape", "Triode", "Pentode", "Transformer", "Transistor"]);
  assert.match(await text(one, "#panel .choice p"), /The lows saturate/);
  assert.match(await text(one, "#panel .groups"), /Range that saturates.*From \(high-pass\).*To \(low-pass\).*passes through clean/s);
  if (shots) {
    await one.screenshot({ path: path.join(shots, "saturacion-en.png") });
    await one.selectOption("#lang", "es"); await one.setViewportSize({ width: 390, height: 844 });
    await one.evaluate(() => document.querySelector("#panel").scrollIntoView()); await one.waitForTimeout(100);
    await one.screenshot({ path: path.join(shots, "saturacion-movil.png") });
    await one.setViewportSize({ width: 1280, height: 900 });
  }
  await one.evaluate(() => { selected = 23; state[23][6] = null; render(); });      // (the block's first version: without the range)
  assert.equal(await one.$$eval("#panel .knob", (l) => l.length), 4);
  assert.equal(await one.evaluate(() => /paso alto|high-pass/.test(document.querySelector("#panel").innerText + knobParams(23).map((P) => P.name))), false);
  await one.evaluate(() => { state[23][0] = null; for (let s = 4; s < 12; s++) state[0][s] = 0; state[12].fill(0); showTab("chain"); });
  assert.equal(await one.evaluate(() => /Saturación(?! suave)|(?<!Soft )Saturation/.test(document.body.innerText)), false);
  await one.click('nav [data-tab="switches"]');
  assert.equal(await one.evaluate(() => [...document.querySelectorAll("#sw3 option")].some((o) => /Saturaci|Saturati/.test(o.textContent))), false);
  console.log("ok   on a footswitch; in English; with an older firmware there is none of it");
  assert.deepEqual(errors, []);
} finally { await finish(); }
