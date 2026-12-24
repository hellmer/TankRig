// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The TOTEMui controls of the editor (tools/editor-ui) under the hand, against the firmware's own code
// (tests/pedal_page.mjs): what they send, and that what the pedal says does not move the one being held.
//   node tests/totem_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import path from "node:path";
process.env.TONE = "1";
const { editor, errors, finish } = await import("./pedal_page.mjs");
const shots = process.argv[2];
const middle = async (page, sel) => { await page.locator(sel).scrollIntoViewIfNeeded(); const b = await page.locator(sel).boundingBox(); return [b.x + b.width / 2, b.y + b.height / 2]; };

try {
  const page = await editor(false, { viewport: { width: 1366, height: 860 } });
  await page.evaluate(() => { setChain([17, 18, 4, 2], [0, 0]); selected = 18; setParam(18, 0, 1); setParam(18, 1, 500); render(); });
  await page.waitForTimeout(200);
  const fuzz = () => page.evaluate(() => state[18][1]), dial = '#panel .knob[data-p="1"] [role=slider]';
  const [x, y] = await middle(page, dial);
  await page.mouse.move(x, y); await page.mouse.down(); await page.mouse.move(x, y - 45, { steps: 5 });
  const held = await fuzz();
  assert.ok(Math.abs(held - 756) < 8, String(held));        // (a quarter of the turn)
  await page.evaluate(() => { state[18][1] = 3; render(); }); await page.waitForTimeout(60);
  assert.equal(await page.getAttribute(dial, "aria-valuenow"), String(held));
  await page.mouse.move(x + 60, y - 46); assert.ok(await fuzz() > held);     // (sideways, nothing; up, on from where it was)
  await page.mouse.up(); await page.waitForTimeout(60);
  assert.equal(await page.getAttribute(dial, "aria-valuenow"), String(await fuzz()));
  const at = await fuzz();
  await page.mouse.wheel(0, 100); await page.waitForTimeout(50); assert.equal(await fuzz(), at);    // (the pointer is not on it)
  await page.mouse.move(x, y); await page.mouse.wheel(0, 100); await page.waitForTimeout(50); assert.equal(await fuzz(), at - 20);
  await page.keyboard.press("ArrowUp"); assert.equal(await fuzz(), at - 19);
  await page.keyboard.press("PageDown"); assert.equal(await fuzz(), at - 121);
  await page.mouse.dblclick(x, y); assert.equal(await fuzz(), await page.evaluate(() => DEFAULTS[18][1]));
  await page.keyboard.press("Tab"); await page.evaluate(() => document.activeElement.blur());
  await page.mouse.wheel(0, 100); await page.waitForTimeout(50); assert.equal(await fuzz(), await page.evaluate(() => DEFAULTS[18][1]));   // (not focused)
  assert.equal(await page.evaluate(() => { state[18].fill(9); requestDump(); return 1; }), 1);
  await page.waitForFunction(() => state[18][1] === DEFAULTS[18][1]);        // (the pedal has it)
  console.log("ok   a knob: drag, wheel, keys, double click, and nobody moves it while held");

  const box = await page.locator("#volume input").boundingBox();
  await page.mouse.click(box.x + box.width / 2, box.y + box.height / 2);
  await page.waitForFunction(() => Math.abs(state[0][0] - 512) < 12);
  await page.waitForTimeout(150);                           // (sent)
  await page.evaluate(() => { state[0][0] = 0; requestDump(); }); await page.waitForFunction(() => Math.abs(state[0][0] - 512) < 12);
  assert.ok(Math.abs(await page.evaluate(() => document.getElementById("volume").value) - 512) < 12);
  console.log("ok   the volume's fader");

  await page.click('.block[data-id="18"] tt-switch'); assert.equal(await page.evaluate(() => state[18][0]), 0);
  assert.equal(await page.getAttribute("#panel .panel-head [role=switch]", "aria-checked"), "false");
  await page.click("#panel .panel-head tt-switch"); assert.equal(await page.evaluate(() => state[18][0]), 1);
  assert.equal(await page.getAttribute('.block[data-id="18"] [role=switch]', "aria-checked"), "true");
  await page.focus('.block[data-id="18"] [role=switch]'); await page.keyboard.press("Space"); assert.equal(await page.evaluate(() => state[18][0]), 0);
  console.log("ok   the switches, in the chain and in the panel");

  for (const tab of ["chain", "presets", "models", "irs", "switches", "knobs", "lights", "tuner", "system"]) {
    await page.click(`nav [data-tab="${tab}"]`); await page.waitForTimeout(80);
    if (shots) await page.screenshot({ path: path.join(shots, tab + ".png") });
  }
  const phone = await editor(true, { viewport: { width: 390, height: 844 }, hasTouch: true });
  for (const tab of ["chain", "presets", "models", "irs", "switches", "knobs", "lights", "tuner", "system"]) {
    await phone.evaluate((t) => showTab(t), tab); await phone.waitForTimeout(80);
    assert.deepEqual(await phone.evaluate(() => [document.documentElement.scrollWidth, document.documentElement.scrollHeight, [...document.querySelectorAll("section:not([hidden]), .work")].filter((e) => e.scrollWidth > e.clientWidth + 1).map((e) => e.id || e.className)]), [390, 844, []], tab);
    if (shots) await phone.screenshot({ path: path.join(shots, tab + "-movil.png") });
  }
  console.log("ok   every section, and nothing sticks out on a phone");
  assert.deepEqual(errors, []);
} finally { await finish(); }
