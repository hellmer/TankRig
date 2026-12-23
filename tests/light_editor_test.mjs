// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The lights' section of the editor, against the firmware's own code (tests/pedal_page.mjs): what is set reaches the
// pedal and comes back, and the drawing does what the pedal's LEDs do, frame by frame (tests/light_test.c).
//   node tests/light_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import path from "node:path";
const { editor, errors, finish, root, tmp } = await import("./pedal_page.mjs");
const shots = process.argv[2], fx = path.join(root, "examples/tankg_fx");
const shot = async (page, name) => { if (shots) await page.screenshot({ path: path.join(shots, name + ".png") }); };

try {
  const page = await editor(false, { viewport: { width: 1280, height: 860 } });
  const cfg = () => page.evaluate(() => state[LGT].slice());
  const reread = async () => { await page.evaluate(() => { state[LGT] = state[LGT].map(() => null); requestDump(); }); await page.waitForFunction(() => state[LGT].every(v => v !== null)); return cfg(); };
  assert.deepEqual(await cfg(), await page.evaluate(() => LIGHT_DEFAULTS));
  await page.click('nav [data-tab="lights"]');
  await page.waitForSelector("#lights .rig svg");
  assert.equal(await page.locator('#lights .kn[role=switch][tabindex]').count(), 0);
  await page.selectOption("#k-anim", "3");
  await page.click('#lights .kn[data-k="0"]'); await page.click('#lights .kn[data-k="9"]');
  await page.focus('#lights .kn[data-k="14"]'); await page.keyboard.press("Space");
  assert.equal(await page.evaluate(() => document.activeElement.dataset.k), "14");
  await page.selectOption("#r-anim", "2");
  await page.selectOption('.own select >> nth=1', "1");
  await page.fill('.own input[type=color]', "#ff00aa"); await page.evaluate(() => document.activeElement.blur());
  await page.waitForTimeout(200);
  assert.deepEqual(await reread(), [3, 40, 254, 61, 2, 40, 71, 25, 0, 0x1F0A, 0, 0]);
  console.log("ok   what is set reaches the pedal and comes back");
  const seen = new Set();
  for (let i = 0; i < 60; i++) { seen.add(await page.evaluate(() => [...document.querySelectorAll("#lights .led")].findIndex(e => e.style.opacity === "1"))); await page.waitForTimeout(50); }
  assert.ok(seen.size > 6 && !seen.has(0) && !seen.has(9) && !seen.has(14), [...seen].join());
  console.log("ok   the drawing moves, over the chosen knobs only");
  await shot(page, "luces");

  await page.click("#lights .reset"); await page.click("#lights .reset"); await page.waitForTimeout(200);
  assert.deepEqual(await reread(), await page.evaluate(() => LIGHT_DEFAULTS));
  console.log("ok   back to the default lights");

  execFileSync("gcc", ["-O2", "-I" + fx, path.join(root, "tests/light_test.c"), path.join(fx, "fx_light.c"), "-o", path.join(tmp, "lt")]);
  const want = execFileSync(path.join(tmp, "lt"), ["trace"]).toString().trim().split("\n").map(l => l.split(" ").map(Number));
  const wrong = await page.evaluate((rows) => {
    const now = { k: 0, r: 0, beat: 0, level: 0, at: 0, dice: 1, twinkle: 0 }, col = [[0xE0, 0x80, 0x3A], [0x3A, 0x9B, 0xE0], [0x9A, 0x6B, 0xE0], [255, 0, 0]];
    return rows.findIndex(([ka, ra, ms, w, ...rgb]) => {
      const L = [ka, 63, 0xB7, 0x5D, ra, 22, 71, 25, 0, 0, LT_OWN | 0x3C9, 0];
      lightTick(L, now, ms, 0, 437);
      return lightKnobs(L, now, 1) !== w || lightRings(L, now, col, [1, 0, 1, 1]).flat().join() !== rgb.join();
    });
  }, want);
  assert.ok(want.length === 1100 && wrong === -1, "frame " + wrong);
  console.log("ok   the drawing is what the pedal's LEDs do, in every animation");

  await page.evaluate(() => { setLight(LT.K_ANIM, 1); setLight(LT.R_ANIM, 7); render(); });
  await page.waitForTimeout(300); await shot(page, "luces-arcoiris");
  await page.evaluate(() => { state[LGT][0] = null; render(); });
  assert.match(await page.textContent("#lights"), /no tiene ajustes de luces/);
  console.log("ok   a firmware without them");

  const phone = await editor(true, { viewport: { width: 390, height: 844 }, hasTouch: true });
  await phone.evaluate(() => showTab("lights"));
  await phone.selectOption("#k-anim", "4"); await phone.waitForTimeout(600); await shot(phone, "luces-movil");
  assert.ok(await phone.evaluate(() => document.querySelector("#s-lights").scrollWidth <= innerWidth));
  await phone.evaluate(() => { setLang("en"); render(); });
  assert.equal(await phone.evaluate(() => [...document.querySelectorAll("#s-lights, #lights")].some(e => /[áéíóúñ¿]/.test(e.textContent))), false);
  console.log("ok   over Bluetooth, on a phone, and in English");
  assert.deepEqual(errors, []);
} finally { await finish(); }
