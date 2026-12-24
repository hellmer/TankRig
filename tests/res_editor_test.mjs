// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The resonance remover's tools in the editor, against the firmware's own code (tests/pedal_page.mjs) with notes going
// through a resonance at 3.2 kHz: found, heard alone, cut, moved on the graph, in a scene, in a preset; in English, over
// Bluetooth, and with an older firmware.
//   node tests/res_editor_test.mjs [folder for screenshots]
import assert from "node:assert/strict";
import path from "node:path";
process.env.TONE = "resonance";
const { editor, errors, finish, piece, settle } = await import("./pedal_page.mjs");
const shots = process.argv[2];
const only = (page) => page.evaluate(() => { setChain([20], [0, 0]); selected = 20; render(); });
const find = async (page) => { await page.click(".res-tools .find"); await page.waitForFunction(() => finding.peaks, null, { timeout: 25000 }); return page.evaluate(() => finding.peaks); };
// how much of the band at 3.2 kHz, and of the one at 700 Hz, comes out (dB)
const passes = (page) => page.evaluate(() => [3200, 700].map((f) => { const b = Math.floor(Math.log(f / V_LO) / Math.log(V_HI / V_LO) * VIEW_BANDS); return view.post[b] - view.pre[b]; }));
const until = (page, fn, arg) => page.waitForFunction(fn, arg, { timeout: 8000 });

try {
  const one = await editor(false, { viewport: { width: 1280, height: 1000 } });
  await only(one);
  await one.waitForSelector(".res-tools .find");
  await one.click(".res-tools .find");
  await until(one, () => finding.secs > 2);
  if (shots) await one.screenshot({ path: path.join(shots, "detectando.png") });
  await one.waitForFunction(() => finding.peaks, null, { timeout: 25000 });
  const peaks = await one.evaluate(() => finding.peaks);
  assert.equal(peaks.length, 1, JSON.stringify(peaks));
  assert.ok(Math.abs(peaks[0].f / 3200 - 1) < 0.05 && peaks[0].db > 5, JSON.stringify(peaks));
  console.log(`ok   found: ${peaks[0].f.toFixed(0)} Hz, +${peaks[0].db.toFixed(1)} dB, and nothing else`);

  await one.click(".res-tools .hear");
  await until(one, () => viewFresh(20) && view.post.length && view.post[10] < view.pre[10] - 40);   // (the notes' lows are gone)
  let [at] = await passes(one);
  assert.ok(at > 3 && at < 8, "heard: " + at);
  assert.equal(await one.evaluate(() => state[20][0]), 1);
  await one.waitForTimeout(4000);                            // (longer than the pedal waits without being asked)
  assert.ok(await one.evaluate(() => view.post[10] < view.pre[10] - 40), "still listening");
  if (shots) await one.screenshot({ path: path.join(shots, "escuchando.png") });
  await one.evaluate(() => { window.keep = keepEar; const send = out.send; out.send = (m) => { if (m[1] !== CC.LISTEN) send(m); }; window.back = () => { out.send = send; }; });
  await until(one, () => view.post[10] > view.pre[10] - 3);
  await one.evaluate(() => back());
  await until(one, () => view.post[10] < view.pre[10] - 40);
  await one.click(".res-tools .ear");
  await until(one, () => view.post[10] > view.pre[10] - 3);
  console.log("ok   that zone heard alone, until told or left");

  // the automatic one's switch: off, the depth it had again, and off from its knob
  const auto = "#panel .auto button", depth = () => one.evaluate(() => state[20][2]);
  await one.evaluate(() => { setParam(20, 2, 700); render(); });
  assert.equal(await one.getAttribute(auto, "aria-checked"), "true");
  await one.click(auto);
  assert.equal(await one.getAttribute(auto, "aria-checked"), "false"); assert.equal(await depth(), 0);
  await one.waitForTimeout(150); await one.evaluate(() => { state[20][2] = -1; requestDump(); }); await until(one, () => state[20][2] === 0);
  await one.click(auto); assert.equal(await depth(), 700);
  if (shots) await one.locator("#panel .groups").screenshot({ path: path.join(shots, "automatico.png") });
  await one.locator('#panel .knob[data-p="2"] [role=slider]').focus();
  await one.evaluate(() => { for (const v of [300, 40, 3, 0]) { const r = document.activeElement.closest("tt-knob"); r.value = v; r.dispatchEvent(new Event("input")); } render(); });
  assert.equal(await one.getAttribute(auto, "aria-checked"), "false");
  await one.click(auto); assert.equal(await depth(), 600);   // (not the 3 the knob went through)
  await one.click(auto); assert.equal(await depth(), 0);
  if (shots) await one.locator("#panel .groups").screenshot({ path: path.join(shots, "automatico-off.png") });
  console.log("ok   the automatic one switched off and on");
  await one.waitForTimeout(700);
  const [was] = await passes(one);
  await one.click(".res-tools .cut");
  await one.waitForTimeout(700);
  let far;
  [at, far] = await passes(one);
  assert.ok(Math.abs(was) < 1 && at < -5 && Math.abs(far) < 1.6, `cut: ${was} ${at} ${far}`);
  assert.equal(await one.textContent(".res-tools .cut"), "Cortada");
  assert.equal(await one.locator(".res-tools .cut:disabled").count(), 1);
  if (shots) await one.screenshot({ path: path.join(shots, "cortada.png") });
  console.log(`ok   cut: ${at.toFixed(1)} dB there, ${far.toFixed(1)} away from it`);

  // its point, dragged to 1 kHz and 20 dB
  const box = await one.locator("#panel canvas").first().boundingBox(), k = box.width / 720;
  const xy = (f, d) => [box.x + Math.log(f / 20) / Math.log(1000) * 720 * k, box.y + (18 + (12 + d) / 36 * 164) * k];
  const now = await one.evaluate(() => [cutHz(state[20][6]), 24 * state[20][7] / 1023]);
  await one.mouse.move(...xy(...now)); await one.mouse.down(); await one.mouse.move(...xy(1500, 12), { steps: 4 }); await one.mouse.move(...xy(1000, 20), { steps: 4 }); await one.mouse.up();
  const then = await one.evaluate(() => [cutHz(state[20][6]), 24 * state[20][7] / 1023]);
  assert.ok(Math.abs(then[0] / 1000 - 1) < 0.02 && Math.abs(then[1] - 20) < 0.5, then.join());
  console.log("ok   its point on the graph, dragged");

  // the wheel on it: its width, and only its; a cut's knobs; the highs back
  await one.mouse.move(...xy(1000, 20)); await one.mouse.wheel(0, -100);
  await until(one, () => state[20].slice(14, 18).join() === "545,520,520,520");
  assert.deepEqual(await one.$$eval("#panel .groups > div", (l) => l.map((g) => g.querySelectorAll(".knob").length)), [3, 3, 3, 3, 4, 2]);
  await one.evaluate(() => { setParam(20, 14, 520); setParam(20, 17, 111); setParam(20, 18, 500); render(); });
  await one.waitForTimeout(700);
  const lift = await one.evaluate(() => view.post[45] - view.pre[45]);
  assert.ok(Math.abs(lift - 5.9) < 1, "highs back: " + lift);
  await one.evaluate(() => { state[20][17] = state[20][18] = 1; requestDump(); }); await until(one, () => state[20][17] === 111 && state[20][18] === 500);
  if (shots) await one.locator("#panel").screenshot({ path: path.join(shots, "brillo.png") });
  console.log(`ok   a width for each; the highs back: ${lift.toFixed(1)} dB`);

  await one.evaluate(() => sceneCmd(SN.ADD, 0)); await until(one, () => state[11][1] === 2);
  await one.evaluate(() => { cut(2000, 6); flush(); sendName("Limpio"); storeCmd(SC.PRESET_SAVE, 1); });
  await until(one, () => presets[1] === "Limpio"); await settle(one);
  const set = await one.evaluate(() => state[20].join());
  await one.evaluate(() => { setParam(20, 9, 0); setParam(20, 14, 9); setParam(20, 17, 8); setParam(20, 18, 7); flush(); storeCmd(SC.PRESET_LOAD, 1); });
  await until(one, () => state[11][0] === 0 && state[20][9] === 0 && state[20][14] === 520 && state[20][17] === 111 && state[20][18] === 500 && state[20][7] > 800);
  await one.evaluate(() => sceneCmd(SN.CUR, 1)); await until(one, (s) => state[20].join() === s, set);
  const b = await piece(one, 1); assert.equal(b.length, 936);
  await one.evaluate(async () => {                           // the same as TGP9, from before the cuts
    const b = (await readPiece(1, "x", () => {})), old = b.slice(0, 752);
    old.set(b.slice(308, 308 + 148), 308); old.fill(255, 456);
    old[3] = 57; new DataView(old.buffer).setUint32(4, PIECES.preset.crc(old), true);
    if (!whole(PIECES.preset, old)) throw new Error("not whole");
    await putPiece(5, old, "x"); storeCmd(SC.PRESET_LOAD, 5);
  });
  await until(one, () => curPreset === 5 && state[11][1] === 2 && state[20][7] === 0 && state[20][0] === 1);
  console.log("ok   in the scenes and in the preset; one from before them comes in with none");

  await one.evaluate(() => { for (const f of [700, 1500, 3000, 6000]) cut(f, 6); });
  assert.match(await one.textContent(".res-tools"), /Los cuatro cortes están en uso/);
  await one.evaluate(() => { window.lacking = []; const real = tr; window.tr = (t, ...x) => { if (!Object.hasOwn(LANGS.en.texts, t)) lacking.push(t); return real(t, ...x); }; });
  await one.selectOption("#lang", "en"); await one.evaluate(() => listenAt(3000));
  assert.match(await one.textContent(".res-tools"), /Find resonances[\s\S]*Listen to a zone[\s\S]*Cut at 3\.0 kHz[\s\S]*You hear only/);
  assert.match(await one.textContent("#panel .groups"), /Cut 1Frequency|Cut 1/);
  assert.deepEqual((await one.evaluate(() => lacking)).filter((t) => /ort|onanc|scuch|oca|loque$/.test(t)), []);
  if (shots) await one.screenshot({ path: path.join(shots, "en.png") });
  await one.evaluate(() => { showTab("presets"); });
  await one.waitForTimeout(1200);
  assert.equal(await one.evaluate(() => ear.on || ear.sent), false, "leaving the panel stops the listening");
  await one.evaluate(() => { showTab("chain"); state[20][18] = null; render(); });
  assert.equal(await one.locator(".res-tools").count(), 0); assert.equal(await one.locator("#panel .knob").count(), 5);
  console.log("ok   no more than four; in English; left on leaving; with an older firmware, as it was");

  const phone = await editor(true, { viewport: { width: 390, height: 844 }, hasTouch: true });
  await only(phone);
  const p2 = await find(phone);
  assert.ok(p2.length === 1 && Math.abs(p2[0].f / 3200 - 1) < 0.05, JSON.stringify(p2));
  assert.ok(await phone.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  await phone.locator(".res-tools").scrollIntoViewIfNeeded();
  if (shots) await phone.screenshot({ path: path.join(shots, "movil.png") });
  console.log("ok   over Bluetooth");
  assert.deepEqual(errors, []);
} finally { await finish(); }
