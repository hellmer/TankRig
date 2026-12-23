// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// What the pedal's knobs do, in the editor, against the firmware's own code (tests/pedal_page.mjs): given and taken away in
// their section, seen in the block's panel, saved with the preset and carried to a file and to another pedal; what a knob
// may not have is refused; an older firmware says so.
//   node tests/knob_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import path from "node:path";
import { download, editor, errors, finish, load, piece, said, settle } from "./pedal_page.mjs";
const shots = process.argv[2];
const F = (b, p) => String(b << 5 | p), knobs = (page) => page.evaluate(() => state[12].slice(0, 14).join(" "));
const none = new Array(14).fill(0);

try {
  const one = await editor(false, { viewport: { width: 1280, height: 900 } });
  await one.evaluate(() => setChain([17, 1, 5, 4, 2, 3], [0, 0]));
  await one.click('nav [data-tab="knobs"]');
  assert.equal(await knobs(one), none.join(" "));
  assert.equal(await one.locator("#knobs .sw").count(), 15);
  assert.equal(await one.locator("#knobs select").count(), 14);          // (the first is the volume)
  const groups = await one.$$eval('#knobs select[data-p="0"] optgroup', (l) => l.map((g) => g.label));
  assert.deepEqual(groups.slice(0, 7), ["Puerta de ruido", "Overdrive", "Pitch", "NAM", "Delay", "Reverb", "Caminos en paralelo"]);
  assert.ok(groups.slice(7).every((g) => /fuera de la cadena/.test(g)));
  // everything on the list is something the pedal takes
  const all = await one.$$eval('#knobs select[data-p="0"] option', (l) => l.map((o) => Number(o.value)));
  for (const v of all) {
    await one.evaluate((x) => { sendNow(12, 5, x); sendNow(12, 6, 0); requestDump(); state[12][5] = -1; }, v);
    await one.waitForFunction((x) => state[12][5] === x, v, { timeout: 5000 });
  }
  await one.selectOption('#knobs select[data-p="5"]', "0");
  assert.equal(new Set(all).size, all.length);
  console.log("ok   each of the " + (all.length - 1) + " functions on the list is taken by the pedal");

  await one.selectOption('#knobs select[data-p="0"]', F(1, 1));
  await one.selectOption('#knobs select[data-p="1"]', F(2, 3));
  await one.selectOption('#knobs select[data-p="2"]', F(5, 1));
  await one.selectOption('#knobs select[data-p="13"]', F(3, 0));
  await one.selectOption('#knobs select[data-p="8"]', F(18, 1));
  assert.match(await one.textContent('#knobs .kn[data-k="10"] p'), /no está en la cadena/);
  await one.evaluate(() => { sendNow(12, 4, 4 << 5 | 3); sendNow(12, 14, 7); });     // (refused: it stays as it was)
  await one.waitForTimeout(200); await one.evaluate(() => requestDump()); await one.waitForTimeout(500);
  const given = [33, 67, 161, 0, 0, 0, 0, 0, 577, 0, 0, 0, 0, 96].join(" ");
  assert.equal(await knobs(one), given);
  assert.equal(await one.textContent('#knobs .kn[data-k="2"] output'), "39 %");
  assert.equal(await one.textContent('#knobs .kn[data-k="15"] output'), "apagado");
  await one.evaluate(() => { for (const [cc, v] of [[99, 12], [98, 14], [6, 0], [38, 3]]) onMidi({ data: [0xBF, cc, v] }); });
  assert.deepEqual(await one.$$eval("#knobs .turned", (l) => l.map((x) => x.dataset.k)), ["3"]);
  if (shots) await one.screenshot({ path: path.join(shots, "knobs.png") });
  await one.click('nav [data-tab="chain"]'); await one.click('.block[data-id="1"] .name');
  assert.equal(await one.textContent('.knob[data-p="1"] .byk'), "K2");
  assert.equal(await one.locator("#panel .byk").count(), 1);
  if (shots) await one.screenshot({ path: path.join(shots, "knobs-bloque.png") });
  console.log("ok   given in its section, seen in the block, and what is not a knob's is refused");

  await one.evaluate(() => { sendName("Con knobs"); storeCmd(SC.PRESET_SAVE, 3); });
  await one.waitForFunction(() => presets[3] === "Con knobs" && curPreset === 3);
  await one.evaluate(() => { sendNow(12, 0, 0); sendNow(12, 1, 0); storeCmd(SC.PRESET_SAVE, 4); });
  await one.waitForFunction(() => curPreset === 4);
  await one.evaluate(() => storeCmd(SC.PRESET_LOAD, 3));
  await one.waitForFunction((g) => state[12].slice(0, 14).join(" ") === g, given, { timeout: 5000 });
  assert.equal((await piece(one, 3)).length, 920);
  console.log("ok   each preset has its own");

  await one.click('nav [data-tab="presets"]'); await settle(one);
  const file = await download(one, '#presets .slot[data-i="3"] .exp'); await said(one, /Exportado/);
  const two = await editor(true, { viewport: { width: 390, height: 780 }, hasTouch: true, isMobile: true });
  await two.click('nav [data-tab="presets"]');
  await load(two, file); await two.waitForSelector(".plan .go:not(:disabled)");
  await two.click(".plan .go"); await said(two, /importado en el hueco 4/);
  await two.evaluate(() => storeCmd(SC.PRESET_LOAD, 3));
  await two.waitForFunction((g) => state[12].slice(0, 14).join(" ") === g, given, { timeout: 5000 });
  await two.click('nav [data-tab="knobs"]');
  assert.ok(await two.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  if (shots) await two.screenshot({ path: path.join(shots, "knobs-movil.png") });
  console.log("ok   to a file and to another pedal, over Bluetooth");

  await two.evaluate(() => { state[12].fill(null); render(); });
  assert.match(await two.textContent("#knobs"), /no deja configurar los knobs/);
  await two.click('nav [data-tab="chain"]');
  assert.deepEqual(errors, []);
  console.log("ok   an older firmware: it says so");
} finally { await finish(); }
