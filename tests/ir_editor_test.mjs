// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The editor's cabinet responses: .wav files of several kinds, what it makes of them (the rate, the length, the level)
// and how it sends them, against a simulated pedal that keeps the pages as the firmware does.
//   node tests/ir_editor_test.mjs [folder for the pages and a screenshot]      (Playwright, with its Chromium)
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";
import { writeFileSync } from "node:fs";
const { chromium } = createRequire(import.meta.url)("playwright");
const page_ = fileURLToPath(new URL("../tools/editor/index.html", import.meta.url)), dir = process.argv[2];

function fakePedal() {
  const port = () => ({ name: "Tank-G FX MIDI 1", state: "connected", close: () => Promise.resolve() });
  const input = port(), output = port(), names = new Array(8).fill("");
  const access = { inputs: new Map([["i", input]]), outputs: new Map([["o", output]]) };
  const p = window.pedal = { pages: {}, names, cur: 127, spoil: -1, got: 0 };
  const tell = (cc, v) => setTimeout(() => input.onmidimessage && input.onmidimessage({ data: [0xBF, cc, v] }), 0);
  const param = (b, n, v) => { tell(99, b); tell(98, n); tell(6, v >> 7); tell(38, v & 127); };
  const entry = (k) => { tell(24, 96 + k); for (const c of names[k]) tell(25, c.charCodeAt(0)); tell(26, names[k] ? 1 : 0); };
  let slot = -1, pg = [], sum = 0, acc = 0, bits = 0, want = 0, rx = [0, 0, 0];
  output.send = ([, cc, v]) => {
    if (cc === 99) rx[0] = v; else if (cc === 98) rx[1] = v; else if (cc === 6) rx[2] = v;
    else if (cc === 38 && rx[0] === 7 && rx[1] === 6) { p.cur = v; tell(35, v); }
    else if (cc === 38 && rx[0] === 7 && rx[1] === 7) { names[v] = ""; entry(v); if (p.cur === v) tell(35, p.cur = 127); }
    else if (cc === 119 && v === 1) {
      tell(118, 4); [10, 0, 0, 0, 0, 0, 0, 0].forEach((id, s) => param(0, 4 + s, id)); param(10, 0, 1); param(10, 1, 512);
      [410, 480, 410, 432, 0, 1, 68, 383].forEach((x, n) => param(6, n, x)); param(6, 18, 78); param(6, 35, 68);
      names.forEach((_, k) => entry(k)); if (!p.old) tell(35, p.cur); tell(119, 2);
    } else if (cc === 36) { slot = v; p.pages[v] = []; pg = []; sum = acc = bits = 0; tell(39, 1); }
    else if (cc === 37) { sum += v; acc |= v << bits; bits += 7; if (bits >= 8) { pg.push(acc & 255); acc >>= 8; bits -= 8; } }
    else if (cc === 39) {
      const all = p.pages[slot];
      if (pg.length !== 256 || (sum & 127) !== v || all.length === p.spoil) { tell(39, 2); return; }
      all.push(pg);
      if (all.length === 1) want = 1 + Math.ceil((pg[8] | pg[9] << 8) * 3 / 256);
      pg = []; sum = acc = bits = 0;
      if (all.length < want) { tell(39, 1); return; }
      names[slot] = String.fromCharCode(...all[0].slice(20, 36).filter(Boolean));
      entry(slot); p.cur = slot; tell(35, slot); tell(39, 4);
    }
  };
  Object.defineProperty(Navigator.prototype, "requestMIDIAccess", { value: async () => access, configurable: true });
}

// a .wav of the function's samples; kind: bits, "f" for float, "x" for the extensible header; n channels, the others noise
function wav(fn, n, rate, kind, channels = 1) {
  const bits = parseInt(kind), float = kind.includes("f"), ext = kind.includes("x"), step = bits / 8 * channels, extra = ext ? 40 : 16;
  const b = Buffer.alloc(12 + 8 + extra + 8 + 5 + 1 + 8 + n * step);
  let at = b.write("RIFF"); at = b.writeUInt32LE(b.length - 8, at); at += b.write("WAVEfmt ", at); at = b.writeUInt32LE(extra, at);
  const f = at;
  b.writeUInt16LE(ext ? 0xFFFE : float ? 3 : 1, f); b.writeUInt16LE(channels, f + 2); b.writeUInt32LE(rate, f + 4);
  b.writeUInt32LE(rate * step, f + 8); b.writeUInt16LE(step, f + 12); b.writeUInt16LE(bits, f + 14);
  if (ext) b.writeUInt16LE(float ? 3 : 1, f + 24);
  at = f + extra; at += b.write("LIST", at); at = b.writeUInt32LE(5, at) + 6;      // (an odd chunk, with its padding)
  at += b.write("data", at); at = b.writeUInt32LE(n * step, at);
  for (let i = 0; i < n; i++) for (let c = 0; c < channels; c++) {
    const v = c ? Math.random() - 0.5 : fn(i / rate);
    if (float) bits === 32 ? b.writeFloatLE(v, at) : b.writeDoubleLE(v, at);
    else if (bits === 8) b.writeUInt8(Math.round(v * 127) + 128, at);
    else b.writeIntLE(Math.round(v * (2 ** (bits - 1) - 1)), at, bits / 8);
    at += bits / 8;
  }
  return b;
}
// three resonances that die away in time tau, with a soft start (a hard one would sound different at each rate)
const RES = [[120, 0.5], [900, 0.3], [3200, 0.4]];
const cab = (tau) => (t) => RES.reduce((a, [f, g]) => a + g * Math.sin(2 * Math.PI * f * t + 0.3), 0) * (1 - Math.exp(-t / 0.0004)) ** 4 * Math.exp(-t / tau) * 0.8;
const file = (name, buffer) => ({ name, mimeType: "audio/wav", buffer });

const browser = await chromium.launch();
try {
  const page = await browser.newPage({ viewport: { width: 1280, height: 800 }, deviceScaleFactor: 2 }), errors = [];
  page.on("pageerror", (e) => errors.push(e.message));
  await page.addInitScript(fakePedal);
  await page.addInitScript(() => localStorage.setItem("tankg-lang", "es"));
  await page.goto("file://" + page_);
  await page.click("#connect");
  await page.click('nav [data-tab="irs"]');
  await page.waitForSelector("#irs .slot");
  const said = (re) => page.waitForFunction((s) => new RegExp(s).test(document.querySelector(".ir-state").textContent), re.source, { timeout: 20000 });
  const put = async (files) => { const [c] = await Promise.all([page.waitForEvent("filechooser"), page.click("#irs .load-free")]); await c.setFiles(files); };
  // what the pedal has in a place: the samples with their gain, as the firmware reads them
  const kept = async (k) => {
    const pages = await page.evaluate((s) => pedal.pages[s], k), b = Buffer.from(pages.flat()), n = b.readUInt32LE(8), g = b.readFloatLE(16);
    let sum = 0;
    const y = Array.from({ length: n }, (_, i) => { const v = b.readIntLE(256 + 3 * i, 3); sum += Math.abs(v); return v / 8388608 * g; });
    assert.equal(b.toString("latin1", 0, 4), "TGI1"); assert.equal(b.readUInt32LE(12), Math.ceil(sum / 4096));
    if (dir) writeFileSync(`${dir}/ir${k}.bin`, b);
    return y;
  };
  const RATE = 44118;
  const power = (y, f, rate = RATE) => { let re = 0, im = 0; y.forEach((v, i) => { const w = 2 * Math.PI * f * i / rate; re += v * Math.cos(w); im -= v * Math.sin(w); }); return 10 * Math.log10(re * re + im * im); };

  // the same response at several rates and in several formats comes out the same
  const kinds = [["16", 44100, 1], ["24", 48000, 1], ["32f", 96000, 2], ["24x", 88200, 2], ["32", 192000, 1], ["64f", 22050, 1]];
  await put(kinds.map(([kind, rate, ch]) => file(`Cab ${kind} ${rate}.wav`, wav(cab(0.006), Math.round(rate * 0.2), rate, kind, ch))));
  await said(/guardada en el pedal/);
  const first = await kept(0);
  for (let k = 0; k < kinds.length; k++) {
    const y = await kept(k);
    let worst = 0;
    for (const f of [60, 120, 300, 900, 2000, 3200, 5000]) worst = Math.max(worst, Math.abs(power(y, f) - power(first, f)));
    console.log(`     ${kinds[k].join(" ")}: ${y.length} samples, ${worst.toFixed(3)} dB apart at most from 60 Hz to 5 kHz`);
    assert.ok(worst < 0.1, kinds[k].join(" "));
  }
  // the level: 0 dB on average over the octaves from 100 Hz to 5 kHz
  let mean = 0;
  for (let i = 0; i < 200; i++) mean += 10 ** (power(first, 100 * 50 ** (i / 199)) / 10) / 200;
  assert.ok(Math.abs(10 * Math.log10(mean)) < 0.1);
  console.log("ok   six formats and rates give the same response, at 0 dB");

  // silence ahead of it goes away; one too long is cut, with a fade; a chosen place; the names
  const at = async (k, f) => { const [c] = await Promise.all([page.waitForEvent("filechooser"), page.click(`#irs .slot[data-k="${k}"] .put`)]); await c.setFiles(f); };
  await at(6, file("Tarde.wav", wav((t) => t < 0.05 ? 0 : cab(0.006)(t - 0.05), 11025, 44100, "24")));
  await said(/Tarde guardada/);
  const late = await kept(6);
  assert.ok(late.findIndex((v) => Math.abs(v) > 1e-3) <= 20 && late.length < first.length + 16, "silence ahead");
  await at(7, file("Sala grandísima de iglesia.WAV", wav(cab(0.2), 44100, 44100, "16")));
  await said(/cortada a 93 ms \(duraba \d+ ms\)/);
  const long = await kept(7);
  assert.equal(long.length, 4096); assert.ok(Math.abs(long[4095]) < 1e-4);
  assert.equal(await page.evaluate(() => pedal.names[7]), "Sala grandisima ".trim());
  console.log("ok   the silence ahead goes, a long one is cut to 93 ms with a fade");

  // what cannot be, and a full bank
  assert.ok(await page.locator("#irs .load-free").isDisabled());
  for (const [name, b, why] of [["Nada.wav", wav(() => 0, 1000, 44100, "16"), /vacío o en silencio/], ["Texto.wav", Buffer.from("hola"), /no es un \.wav/], ["Ley.wav", (() => { const w = wav(cab(0.01), 1000, 44100, "8"); w.writeUInt16LE(6, 20); return w; })(), /comprimido/]]) {
    await at(5, file(name, b)); await said(why);
  }
  await page.evaluate(() => { pedal.spoil = 3; });
  await at(5, file("Mala.wav", wav(cab(0.006), 8000, 44100, "16"))); await said(/rechazado por el pedal/);
  await page.evaluate(() => { pedal.spoil = -1; });
  console.log("ok   says why a file cannot be used, or the pedal refused it");
  await page.click('#irs .slot[data-k="2"] .use');
  await page.waitForFunction(() => pedal.cur === 2 && document.querySelector('#irs .slot.cur')?.dataset.k === "2");
  if (dir) await page.screenshot({ path: `${dir}/editor-pantallas.png` });
  await page.click('#irs .slot[data-k="1"] .del'); await page.click('#irs .slot[data-k="1"] .del');
  await page.waitForFunction(() => pedal.names[1] === "" && !document.querySelector('#irs .slot[data-k="1"] .del'));
  await page.click('nav [data-tab="chain"]');
  await page.click('.block[data-id="10"] .name');
  await page.selectOption("#ir-pick", "0");
  await page.waitForFunction(() => pedal.cur === 0 && document.querySelector('.block[data-id="10"] .sub').textContent === "Cab 16 44100");
  await page.waitForTimeout(700);
  if (dir) await page.screenshot({ path: `${dir}/editor-pantalla-cadena.png` });
  console.log("ok   uses, deletes, and the block chooses among them");
  // a firmware from before the cabinet
  await page.evaluate(() => { pedal.old = true; }); await page.click("#connect"); await page.click("#connect");
  await page.waitForFunction(() => /estado leído/.test(document.getElementById("status").textContent));
  assert.equal(await page.locator('.lib[data-lib="10"]').count(), 0);
  await page.click('nav [data-tab="irs"]'); assert.match(await page.textContent("#irs"), /no tiene el bloque Pantalla/);
  console.log("ok   with an older firmware the block is not offered");
  assert.deepEqual(errors, []);
} finally { await browser.close(); }
