// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// Presets to a file and back, between two pedals: the editor in Chromium against the firmware's own store and protocol,
// compiled for the computer (tests/pedal_sim.c). The second pedal is over Bluetooth, in a phone-sized page.
//   node tests/preset_files_test.mjs [folder for screenshots]      needs gcc with -m32, and playwright
import assert from "node:assert/strict";
import { execFileSync, spawn } from "node:child_process";
import { mkdtempSync, readFileSync, readdirSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { createRequire } from "node:module";
import { tmpdir } from "node:os";
import path from "node:path";
const root = path.resolve(import.meta.dirname, ".."), shots = process.argv[2], tmp = mkdtempSync(path.join(tmpdir(), "presets-"));
const { chromium } = createRequire(import.meta.url)("playwright");
const html = readFileSync(path.join(root, "tools/editor/index.html"), "utf8");

// ---- the pedals ----
const fx = path.join(root, "examples/tankg_fx"), main = readFileSync(path.join(fx, "main.c"), "utf8");
const from = main.indexOf("/* ---- the editor's MIDI protocol"), to = main.indexOf("/* ---- knobs, footswitches ---- */");
assert.ok(from > 0 && to > from);
writeFileSync(path.join(tmp, "ed_protocol.inc"), main.slice(from, to));
execFileSync("gcc", ["-m32", "-O2", "-w", "-fno-strict-aliasing", "-I" + fx, "-I" + tmp, path.join(root, "tests/pedal_sim.c"),
  ...readdirSync(fx).filter((f) => /^fx_.*\.c$/.test(f)).map((f) => path.join(fx, f)), "-lm", "-o", path.join(tmp, "pedal")]);
function pedal(ble) {
  const p = spawn(path.join(tmp, "pedal"), ble ? ["ble"] : [], { stdio: ["pipe", "pipe", "inherit"] });
  p.on("exit", (code) => { if (code) { console.error("the pedal stopped:", code); process.exit(1); } });
  return p;
}
// in the page: MIDI ports, or Bluetooth, over the two functions that reach the program
function ports(ble) {
  let left = [];                                             // (half a message may come)
  const messages = (bytes) => { left.push(...bytes); const l = []; while (left.length >= 2) l.push([0xBF, ...left.splice(0, 2)]); return l; };
  if (!ble) {
    const port = () => ({ name: "Tank-G FX MIDI 1", state: "connected", close: () => Promise.resolve() }), input = port(), output = port();
    let queue = [];
    output.send = (m) => { if (!queue.length) queueMicrotask(() => { toPedal(queue); queue = []; }); queue.push(m[1], m[2]); };
    window.fromPedal = (bytes) => { for (const data of messages(bytes)) if (input.onmidimessage) input.onmidimessage({ data: window.spoil ? spoil(data) : data }); };
    const access = { inputs: new Map([["i", input]]), outputs: new Map([["o", output]]) };
    Object.defineProperty(Navigator.prototype, "requestMIDIAccess", { value: async () => access, configurable: true });
    return;
  }
  delete Navigator.prototype.requestMIDIAccess;
  const io = new EventTarget(), device = Object.assign(new EventTarget(), { name: "Tank-G FX" });
  io.startNotifications = async () => io;
  io.writeValueWithResponse = async (d) => { const l = []; bleUnpack(d, (m) => l.push(m[1], m[2])); await toPedal(l); };
  window.fromPedal = (bytes) => { const l = messages(bytes); while (l.length) { const [d, n] = blePacket(l, 182, 5); l.splice(0, n); io.value = new DataView(d.buffer); io.dispatchEvent(new Event("characteristicvaluechanged")); } };
  device.gatt = { connected: false, disconnect() { this.connected = false; }, connect: async () => { device.gatt.connected = true; return { getPrimaryService: async () => ({ getCharacteristic: async () => io }) }; } };
  Object.defineProperty(Navigator.prototype, "bluetooth", { value: { requestDevice: async () => device }, configurable: true });
}

const server = createServer((q, r) => { r.setHeader("content-type", "text/html"); r.end(html); }).listen(0, "127.0.0.1");
await new Promise((r) => server.once("listening", r));
const browser = await chromium.launch(), errors = [], open = [];
async function editor(ble, options) {
  const p = pedal(ble), ctx = await browser.newContext({ locale: "es-ES", deviceScaleFactor: 2, acceptDownloads: true, ...options }), page = await ctx.newPage();
  open.push(p);
  page.on("pageerror", (e) => errors.push(e.message));
  await page.exposeFunction("toPedal", (l) => { p.stdin.write(Buffer.from(l)); });
  await page.addInitScript(ports, ble);
  await page.goto(`http://127.0.0.1:${server.address().port}/`);
  let bytes = [], going = false;                             // (what comes while the page takes the last goes together)
  p.stdout.on("data", async (d) => {
    bytes.push(...d);
    if (going) return;
    going = true;
    while (bytes.length) { const b = bytes; bytes = []; await page.evaluate((l) => window.fromPedal(l), b).catch(() => {}); }
    going = false;
  });
  await page.click("#connect");
  await page.waitForFunction(() => /estado leído/.test(document.getElementById("status").textContent), null, { timeout: 20000 });
  return page;
}
const said = (page, re) => page.waitForFunction((s) => new RegExp(s).test(document.querySelector(".file-state")?.textContent), re.source, { timeout: 60000 });
const names = (page) => page.evaluate(() => ({ presets: presets.filter(Boolean), models: models.filter(Boolean), irs: irs.filter(Boolean) }));
const load = async (page, file) => { const [c] = await Promise.all([page.waitForEvent("filechooser"), page.click("#preset-files .open")]); await c.setFiles(file); };
const download = async (page, click) => { const [d] = await Promise.all([page.waitForEvent("download", { timeout: 60000 }), page.click(click)]); const f = path.join(tmp, d.suggestedFilename()); await d.saveAs(f); return f; };
const settle = (page) => page.waitForFunction(() => !pedalBusy);
// what the pedal plays: the chain and the parameters of its blocks
const playing = (page) => page.evaluate(() => JSON.stringify([state[0].slice(4, 12), ...[1, 2, 3, 4, 5, 9, 10, 16, 17, 18, 19, 20].map((b) => state[b]), state[8].slice(0, 12)]));
const piece = (page, id) => page.evaluate(async (i) => [...await readPiece(i, "x", () => {})], id);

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
  assert.deepEqual((await one.evaluate(() => lacking)).filter((t) => !["Mute", "Tank-G FX", "Bluetooth", "Presets", "CPU"].includes(t)), []);
  await one.evaluate(() => { hasFiles = false; render(); });
  assert.match(await one.textContent("#preset-files"), /install the latest tankg_fx/);
  assert.equal(await one.locator(".exp").count(), 0);
  console.log("ok   in English; an older firmware is told to update");
  assert.deepEqual(errors, []);
} finally { for (const p of open) p.stdin.end(); await browser.close(); server.close(); }
