// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The scenes in the editor, against the firmware's own code (tests/pedal_page.mjs): made, changed, copied and deleted from
// the page; a knob moved just before a change stays in its scene; they come back with the preset, and go to a file and to
// another pedal; an older firmware shows none of it.
//   node tests/scene_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import path from "node:path";
import { download, editor, errors, finish, load, piece, said, settle } from "./pedal_page.mjs";
const shots = process.argv[2];
const scene = (page, cur, n) => page.waitForFunction(([c, k]) => state[11][0] === c && state[11][1] === k, [cur, n], { timeout: 5000 });
const val = (page, b, p) => page.evaluate(([x, y]) => state[x][y], [b, p]);
const pick = (page, k) => page.click(`#scenes .seg button:nth-child(${k})`);

try {
  const one = await editor(false, { viewport: { width: 1280, height: 900 } });
  await one.evaluate(() => setChain([17, 1, 2, 3], [0, 0]));
  await scene(one, 0, 1);
  assert.equal(await one.locator("#scenes .seg button").count(), 1);
  assert.equal(await one.locator("#scenes .del").count(), 0);
  await one.click("#scenes .add"); await scene(one, 1, 2);
  // the chorus: the overdrive on, the delay longer
  await one.click('.block[data-id="1"] .toggle');
  await one.evaluate(() => setParam(2, 3, 900));           // (still on its way when the scene changes)
  await pick(one, 1); await scene(one, 0, 2);
  await one.waitForFunction(() => state[1][0] === 0 && state[2][3] === 400);
  await pick(one, 2); await scene(one, 1, 2);
  await one.waitForFunction(() => state[1][0] === 1 && state[2][3] === 900);
  await one.waitForTimeout(200);
  assert.deepEqual([await val(one, 1, 0), await val(one, 2, 3)], [1, 900]);
  console.log("ok   two scenes, each with its own, and a knob still on its way stays in the one it was moved in");

  await one.click("#scenes .add"); await scene(one, 2, 3);
  await one.evaluate(() => { setParam(3, 0, 1); selected = 1; render(); });
  await one.waitForTimeout(100);
  if (shots) await one.screenshot({ path: path.join(shots, "escenas.png") });
  await one.selectOption("#scenes select", "0"); await one.waitForTimeout(200);
  await pick(one, 1); await scene(one, 0, 3);
  await one.waitForFunction(() => state[1][0] === 1 && state[2][3] === 900 && state[3][0] === 1);
  // a block alike in all, asking first
  await one.evaluate(() => { setParam(1, 1, 77); render(); });
  await one.click("#panel .same"); assert.equal(await one.textContent("#panel .same"), "¿Copiar a las demás?");
  await one.click("#panel .same"); await one.waitForTimeout(150);
  await pick(one, 2); await scene(one, 1, 3); await one.waitForFunction(() => state[1][1] === 77);
  assert.equal(await val(one, 3, 0), 0);                    // (the reverb: as it was here)
  await one.click("#scenes .del"); await one.click("#scenes .del"); await scene(one, 0, 2);
  console.log("ok   copies a scene, makes a block alike in all, deletes one");

  // the footswitches
  await one.click('nav [data-tab="switches"]');
  assert.deepEqual(await one.$$eval("#sw0 option", (l) => l.map((o) => o.textContent).filter((t) => /Escena/.test(t))),
    ["Escena 1", "Escena 2", "Escena 3 (sin crear)", "Escena 4 (sin crear)", "Escena siguiente", "Escena anterior"]);
  await one.selectOption("#sw0", String(10 << 7)); await one.selectOption("#sw3", String(10 << 7 | 1)); await one.selectOption("#sw6", String(11 << 7));
  await one.waitForTimeout(200); await one.evaluate(() => requestDump()); await one.waitForTimeout(500);
  assert.deepEqual(await one.evaluate(() => [state[8][0], state[8][3], state[8][6]]), [1280, 1281, 1408]);
  if (shots) await one.screenshot({ path: path.join(shots, "escenas-pedales.png") });

  // saved, and loaded again in its first scene
  await one.click('nav [data-tab="chain"]');
  await one.evaluate(() => { setParam(1, 2, 111); sceneCmd(SN.CUR, 1); });
  await scene(one, 1, 2);
  await one.evaluate(() => { setParam(1, 2, 222); flush(); sendName("Estrofa"); storeCmd(SC.PRESET_SAVE, 3); });
  await one.waitForFunction(() => presets[3] === "Estrofa" && curPreset === 3);
  await one.evaluate(() => { sceneCmd(SN.DELETE, 0); setParam(1, 2, 5); }); await scene(one, 0, 1);
  await one.evaluate(() => { flush(); storeCmd(SC.PRESET_LOAD, 3); }); await scene(one, 0, 2);
  await one.waitForFunction(() => state[1][2] === 111);
  await pick(one, 2); await scene(one, 1, 2); await one.waitForFunction(() => state[1][2] === 222);
  console.log("ok   on the footswitches; saved with the preset, which loads in its first scene");

  // to a file and into another pedal
  await one.click('nav [data-tab="presets"]'); await settle(one);
  const file = await download(one, '#presets .slot[data-i="3"] .exp'); await said(one, /Exportado/);
  const two = await editor(true, { viewport: { width: 390, height: 780 }, hasTouch: true, isMobile: true });
  await two.click('nav [data-tab="presets"]');
  await load(two, file); await two.waitForSelector(".plan .go:not(:disabled)");
  await two.click(".plan .go"); await said(two, /importado en el hueco 4/);
  assert.deepEqual(await piece(two, 3), await piece(one, 3));
  await two.evaluate(() => storeCmd(SC.PRESET_LOAD, 3)); await scene(two, 0, 2);
  await two.click('nav [data-tab="chain"]'); await pick(two, 2); await scene(two, 1, 2);
  await two.waitForFunction(() => state[1][2] === 222);
  assert.ok(await two.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  if (shots) await two.screenshot({ path: path.join(shots, "escenas-movil.png") });
  console.log("ok   to a file and into another pedal, with its scenes");

  // a file from before them: TGP6, its first 304 bytes
  await two.evaluate(async () => {
    const b = (await readPiece(3, "x", () => {})).slice(0, 304);
    b[3] = 54; new DataView(b.buffer).setUint32(4, PIECES.preset.crc(b), true);
    if (!whole(PIECES.preset, b)) throw new Error("not whole");
    await putPiece(5, b, "x"); storeCmd(SC.PRESET_LOAD, 5);
  });
  await scene(two, 0, 1); await two.waitForFunction(() => state[1][2] === 111);
  console.log("ok   a preset from before the scenes comes in with one");

  // in English, and with an older firmware
  await one.evaluate(() => { window.lacking = []; const real = tr; window.tr = (t, ...x) => { if (!Object.hasOwn(LANGS.en.texts, t)) lacking.push(t); return real(t, ...x); }; });
  await one.selectOption("#lang", "en"); await one.click('nav [data-tab="chain"]');
  assert.match(await one.textContent("#scenes"), /Scene[\s\S]*Add scene[\s\S]*Copy to…[\s\S]*Delete scene/);
  if (shots) await one.screenshot({ path: path.join(shots, "escenas-en.png") });
  await one.click('nav [data-tab="switches"]');
  assert.deepEqual((await one.evaluate(() => lacking)).filter((t) => !["Mute", "Tank-G FX", "Bluetooth", "Presets", "Knobs", "CPU", "Overdrive", "Tube Screamer", "Fuzz", "Lo-fi", "NAM", "Pitch", "Delay", "Reverb", "Drive"].includes(t)), []);
  await one.evaluate(() => { state[11][0] = null; showTab("chain"); });
  assert.equal(await one.isHidden("#scenes"), true); assert.equal(await one.locator("#panel .same").count(), 0);
  await one.click('nav [data-tab="switches"]');
  assert.equal(await one.evaluate(() => /Scene/.test(document.getElementById("switches").textContent)), false);
  console.log("ok   in English; with an older firmware there is none of it");
  assert.deepEqual(errors, []);
} finally { await finish(); }
