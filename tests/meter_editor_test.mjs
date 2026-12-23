// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The level meter in the panel of every block, against the firmware's own code (tests/pedal_page.mjs) with a -12 dBFS
// sine going in: in series, in two paths, over Bluetooth.
//   node tests/meter_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import path from "node:path";
process.env.TONE = "1";
const { editor, errors, finish } = await import("./pedal_page.mjs");
const shots = process.argv[2];
const near = (page, id, pkIn, pkOut) => page.waitForFunction(([b, i, o]) => viewFresh(b) && Math.abs(view.pkIn - i) < 1 && (o === null || Math.abs(view.pkOut - o) < 1), [id, pkIn, pkOut], { timeout: 8000 });

try {
  const one = await editor(false, { viewport: { width: 1280, height: 900 } });
  for (const id of [1, 2, 3, 4, 5, 10, 16, 17, 18, 19, 20, 21, 22]) {
    await one.evaluate((b) => { setChain([b], [0, 0]); setParam(b, 0, 0); selected = b; render(); }, id);
    await near(one, id, -12, -12);                          // (off: the signal passes)
    assert.ok(await one.$("#panel canvas[data-view]"));
  }
  console.log("ok   what goes in and comes out, in each of the 13 blocks");

  await one.evaluate(() => { setChain([19, 1, 2], [0, 0]); setParam(19, 0, 1); setParam(19, 11, 716); selected = 2; render(); });
  await near(one, 2, -6, -6);
  if (shots) await one.screenshot({ path: path.join(shots, "medidor-delay.png") });
  await one.evaluate(() => { setChain([19, 1, 2], [1, 2]); selected = 1; render(); });
  await near(one, 1, -12, -12);
  await one.evaluate(() => { selected = 19; render(); }); await near(one, 19, -12, -6);
  console.log("ok   with what comes before applied, in series and in its path");

  const phone = await editor(true, { viewport: { width: 390, height: 844 }, hasTouch: true });
  await phone.evaluate(() => { selected = 3; render(); }); await near(phone, 3, -12, null);
  console.log("ok   over Bluetooth");
  assert.deepEqual(errors, []);
} finally { await finish(); }
