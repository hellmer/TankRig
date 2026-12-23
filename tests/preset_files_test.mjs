// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// Presets to a file and back, between two pedals: the editor in Chromium against the firmware's own store and protocol,
// compiled for the computer (tests/pedal_page.mjs). The second pedal is over Bluetooth, in a phone-sized page.
//   node tests/preset_files_test.mjs [folder for screenshots]      needs gcc with -m32, and playwright
import assert from "node:assert/strict";
import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import { download, editor, errors, finish, load, names, piece, playing, said, settle, tmp } from "./pedal_page.mjs";
const shots = process.argv[2];

try {
  // ---- the first pedal: two captures, two cabinets, three presets ----
  const one = await editor(false, { viewport: { width: 1280, height: 860 } });
  await one.evaluate(async () => {
    const wait = async (f) => { for (let i = 0; !f(); i++) { if (i > 1000) throw new Error("waited for " + f); await new Promise((r) => setTimeout(r, 20)); } };
    const capture = async (k, name) => {
      sendNow(4, 4, k & 1); sendName(name); storeCmd(SC.MODEL_TARGET, k); pendingSlot = k;
      await sendModel(Array.from({ length: A2_WEIGHTS }, (_, i) => Math.sin(i * (k + 1)) / 8), () => {});
      await wait(() => models[k] === name);
    };
    const cabinet = async (k, name) => {
      const x = Float64Array.from({ length: 3000 + 900 * k }, (_, i) => Math.exp(-i / 400) * Math.cos(i * i * (k + 1)));
      await sendPages(CC.IR_BEGIN, k, irPages(makeIr({ x, rate: 44100 }), name), () => {}); await wait(() => irs[k] === name && curIr === k);
    };
    const preset = async (k, name, chain, model, ir) => {
      storeCmd(SC.MODEL_USE, model); storeCmd(SC.IR_USE, ir); await wait(() => curModel === model && curIr === ir);
      setChain(chain, [0, 0]); sendNow(1, 1, 100 + k); sendNow(19, 4, 300 + k); sendNow(8, 0, 1 << 7 | 18); sendName(name); storeCmd(SC.PRESET_SAVE, k); await wait(() => presets[k] === name && curPreset === k);
    };
    await capture(3, "Ampeg <b>"); await capture(7, "Mesa");
    await cabinet(0, "4x12"); await cabinet(5, "8x10");
    await preset(1, "Octava/Fuzz", [5, 18, 4, 10], 3, 5);
    await preset(4, "Limpio", [17, 4, 10, 19], 7, 5);
    await preset(9, "Sin ampli", [1, 2], 7, 0);
  });
  await one.click('nav [data-tab="presets"]');
  await settle(one);
  const before = await playing(one);
  if (shots) await one.screenshot({ path: path.join(shots, "exportar.png") });
  const single = await download(one, '#presets .slot[data-i="1"] .exp'); await said(one, /Exportado/);
  assert.equal(path.basename(single), "Octava-Fuzz.tankg.json");
  const s = JSON.parse(readFileSync(single, "utf8"));
  assert.deepEqual([s.presets.length, s.captures.map((c) => c.name), s.cabinets.map((c) => c.name)], [1, ["Ampeg <b>"], ["8x10"]]);
  await one.waitForTimeout(100);
  const t0 = Date.now(), all = await download(one, "#preset-files .all"); await settle(one);
  const a = JSON.parse(readFileSync(all, "utf8"));
  assert.deepEqual([a.presets.map((p) => [p.name, p.slot, p.capture, p.cabinet]), a.captures.length, a.cabinets.length],
    [[["Octava/Fuzz", 2, 0, 0], ["Limpio", 5, 1, 0], ["Sin ampli", 10, null, null]], 2, 1]);
  assert.equal(await playing(one), before);
  console.log(`ok   exports one and all (${Date.now() - t0} ms), each capture and cabinet once, and nothing that plays changes`);

  // the same pedal again: nothing is stored twice, and it can go over the one there, asking first
  await load(one, single);
  await one.waitForSelector(".plan .go:not(:disabled)");
  assert.match(await one.textContent(".plan"), /Captura Ampeg <b>: ya está en el pedal[\s\S]*Pantalla 8x10: ya está en el pedal/);
  assert.equal(await one.inputValue(".plan select"), "0");
  await one.selectOption(".plan select", "4");
  await one.click(".plan .go"); assert.equal(await one.textContent(".plan .go"), "¿Sustituir los que hay?");
  if (shots) await one.screenshot({ path: path.join(shots, "importar.png") });
  await one.click(".plan .go"); await said(one, /importado en el hueco 5/);
  assert.deepEqual(await names(one), { presets: ["Octava/Fuzz", "Octava/Fuzz", "Sin ampli"], models: ["Ampeg <b>", "Mesa"], irs: ["4x12", "8x10"] });
  assert.deepEqual(await piece(one, 4), await piece(one, 1));
  assert.equal(await playing(one), before);
  console.log("ok   back into the same pedal: the capture and the cabinet are recognised");

  // ---- the second pedal, empty but for a capture in the first place, over Bluetooth ----
  const two = await editor(true, { userAgent: "Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) AppleWebKit/605.1.15 Mobile/15E148", viewport: { width: 390, height: 780 }, hasTouch: true, isMobile: true });
  await two.evaluate(async () => { sendName("Otra"); storeCmd(SC.MODEL_TARGET, 0); await sendModel(new Array(A2_WEIGHTS).fill(0.01), () => {}); while (models[0] !== "Otra") await new Promise((r) => setTimeout(r, 20)); });
  await two.click('nav [data-tab="presets"]');
  const was = await playing(two);
  await load(two, all);
  await two.waitForSelector(".plan .go:not(:disabled)");
  assert.deepEqual(await two.$$eval(".plan select", (l) => l.map((x) => x.value)), ["1", "4", "9"]);
  assert.ok(await two.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  if (shots) await two.screenshot({ path: path.join(shots, "importar-movil.png") });
  await two.click(".plan .go"); await said(two, /3 presets importados/);
  assert.equal(await playing(two), was);
  await two.waitForTimeout(300);
  assert.deepEqual(await names(two), { presets: ["Octava/Fuzz", "Limpio", "Sin ampli"], models: ["Otra", "Ampeg <b>", "Mesa"], irs: ["8x10"] });
  assert.deepEqual(await piece(two, 64 + 1), await piece(one, 64 + 3));
  assert.deepEqual(await piece(two, 64 + 2), await piece(one, 64 + 7));
  assert.deepEqual(await piece(two, 96), await piece(one, 96 + 5));
  // loaded in both, they play the same, with the capture and the cabinet in their new places
  for (const k of [1, 9]) {
    for (const page of [one, two]) { await page.evaluate((i) => storeCmd(SC.PRESET_LOAD, i), k); await page.waitForFunction((i) => curPreset === i, k); await page.waitForTimeout(1200); await page.evaluate(() => requestDump()); await page.waitForTimeout(500); }
    assert.equal(await playing(two), await playing(one));
    if (k === 1) assert.deepEqual(await two.evaluate(() => [curModel, curIr, state[4][3]]), [1, 0, 1]);
  }
  console.log("ok   into another pedal, over Bluetooth: they play the same, with what they need in other places");

  // on an iPhone the file goes to the share sheet, on a tap
  await two.evaluate(() => { navigator.canShare = () => true; navigator.share = async ({ files }) => { window.shared = [files[0].name, await files[0].text()]; }; });
  await two.click('#presets .slot[data-i="9"] .exp'); await said(two, /Archivo listo/);
  await two.click("#preset-files .share");
  await two.waitForFunction(() => window.shared);
  assert.equal(await two.evaluate(() => shared[0]), "Sin ampli.tankg.json");
  console.log("ok   shares the file where it cannot be downloaded");

  // ---- no room for the capture: it says so, and the preset names none rather than someone else's ----
  await two.evaluate(async () => { for (let k = 0; k < 16; k++) if (!models[k]) { const b = await readPiece(64, "Otra", () => {}); b[17] = 65 + k; await putPiece(64 + k, b, "x"); } });
  await two.waitForFunction(() => models.every(Boolean));
  for (const k of [1, 2]) { await two.evaluate(async (i) => { const b = await readPiece(64, "Otra", () => {}); await putPiece(64 + i, b, "x"); }, k); }
  await two.waitForTimeout(300);
  await load(two, single); await two.waitForSelector(".plan .lack");
  assert.match(await two.textContent(".plan .lack"), /no quedan huecos/);
  await two.selectOption(".plan select", "14"); await two.click(".plan .go"); await said(two, /importado en el hueco 15/);
  assert.equal((await piece(two, 14))[24], 127);
  console.log("ok   with no room for a capture it says so, and the preset names none");

  // ---- what is not a preset file, or comes damaged ----
  const bad = async (name, text, why) => { const f = path.join(tmp, name); writeFileSync(f, text); await load(one, f); await said(one, why); };
  await bad("a.json", "hola", /no es un archivo de presets/);
  await bad("b.json", "{}", /no es un archivo de presets/);
  await bad("c.json", JSON.stringify({ ...s, version: 2 }), /versión más nueva/);
  await bad("d.json", JSON.stringify({ ...s, captures: [] }), /dañado/);
  const flip = Buffer.from(s.captures[0].data, "base64"); flip[3000] ^= 1;
  await bad("e.json", JSON.stringify({ ...s, captures: [{ data: flip.toString("base64") }] }), /dañado/);
  // a message lost on the way: the page is asked for again
  await one.evaluate(() => { let n = 0; window.spoil = (d) => d[1] === 37 && ++n === 400 ? [0xBF, 37, d[2] ^ 1] : d; });
  const again = await download(one, '#presets .slot[data-i="1"] .exp'); await settle(one);
  assert.equal(readFileSync(again, "utf8"), readFileSync(single, "utf8"));
  // the pedal checks too: a piece whose CRC is wrong is refused, and its place stays empty
  for (const [id, from] of [[12, 1], [64, 67], [97, 96]])
    assert.match(await one.evaluate(async ([to, i]) => { const b = await readPiece(i, "x", () => {}); b[270] ^= 1; try { await putPiece(to, b, "x"); } catch (e) { return e.message; } }, [id, from]), /rechazado/);
  await one.waitForTimeout(200);
  assert.deepEqual(await names(one), { presets: ["Octava/Fuzz", "Octava/Fuzz", "Sin ampli"], models: ["Ampeg <b>", "Mesa"], irs: ["4x12", "8x10"] });
  console.log("ok   says what is wrong with a file, and reads again a page that came wrong");

  // ---- in English, and with an older firmware ----
  await one.evaluate(() => { window.lacking = []; const real = tr; window.tr = (t, ...x) => { if (!Object.hasOwn(LANGS.en.texts, t)) lacking.push(t); return real(t, ...x); }; });
  await one.selectOption("#lang", "en");
  await load(one, all); await one.waitForSelector(".plan .go:not(:disabled)");
  assert.match(await one.textContent(".plan"), /already in the pedal/);
  await one.click(".plan .home");
  assert.deepEqual(await one.$$eval(".plan select", (l) => l.map((x) => x.value)), ["1", "4", "9"]);
  if (shots) await one.screenshot({ path: path.join(shots, "importar-en.png") });
  await one.click(".plan .no"); assert.equal(await one.locator(".plan").count(), 0);
  assert.deepEqual((await one.evaluate(() => lacking)).filter((t) => !["Mute", "Tank-G FX", "Bluetooth", "Presets", "Knobs", "CPU"].includes(t)), []);
  await one.evaluate(() => { hasFiles = false; render(); });
  assert.match(await one.textContent("#preset-files"), /install the latest tankg_fx/);
  assert.equal(await one.locator(".exp").count(), 0);
  console.log("ok   in English; an older firmware is told to update");
  assert.deepEqual(errors, []);
} finally { await finish(); }
