// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The editor over Bluetooth: its packets against the firmware's codec, then the page in a phone-sized Chromium with a
// simulated pedal behind navigator.bluetooth (connect, read the state, change something, load a capture, lose the link).
//   node tests/ble_editor_test.mjs [folder for screenshots]     needs cc and playwright
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync } from "node:fs";
import { createServer } from "node:http";
import { createRequire } from "node:module";
import { tmpdir } from "node:os";
import path from "node:path";
const root = path.resolve(import.meta.dirname, ".."), html = readFileSync(path.join(root, "tools/editor/index.html"), "utf8");
const { chromium } = createRequire(import.meta.url)("playwright");

// ---- the codec ----
const exe = path.join(mkdtempSync(path.join(tmpdir(), "ble-")), "t");
execFileSync("cc", ["-std=c11", "-O1", "-Wall", "-I" + path.join(root, "bt/ble"), "-o", exe, path.join(root, "tests/ble_midi_test.c")]);
const cut = (a, b) => { const i = html.indexOf(a), j = html.indexOf(b, i); assert.ok(i > 0 && j > i); return html.slice(i, j); };
const { blePacket, bleUnpack } = new Function(cut("function blePacket", "class BlePort") + "return { blePacket, bleUnpack };")();
const hex = (m) => m.map((x) => x.toString(16).padStart(2, "0")).join(" ");
const msgs = Array.from({ length: 3000 }, (_, i) => i % 97 === 50 ? [0x90, i & 127, 100] : [0xBF, [99, 98, 6, 38, 21][i % 5], (i * 37) & 127]);
for (const max of [20, 21, 182, 244]) {
  let left = msgs.slice(), packets = [];
  while (left.length) { const [d, n] = blePacket(left, max, packets.length * 100 & 0x1FFF); assert.ok(n > 0 && d.length <= max); packets.push(Buffer.from(d).toString("hex")); left = left.slice(n); }
  const got = execFileSync(exe, ["dec"], { input: packets.join("\n") + "\n" }).toString().trim().split("\n");
  assert.deepEqual(got, msgs.map(hex));
  const back = [], lines = execFileSync(exe, ["enc", String(max)], { input: msgs.map(hex).join("\n") + "\n" }).toString().trim().split("\n");
  for (const l of lines) { const d = Buffer.from(l, "hex"); assert.ok(d.length <= max); bleUnpack(d, (m) => back.push(hex(m))); }
  assert.deepEqual(back, msgs.map(hex));
  console.log(`packets of ${max}: ${packets.length} to the pedal, ${lines.length} from it, every message through`);
}

// ---- the page ----
function fakeBluetooth() {
  delete Navigator.prototype.requestMIDIAccess;              // (as Bluefy: Bluetooth and no MIDI)
  const pedal = window.pedal = { got: [], sizes: [], connects: 0, max: 182, fail: 0, nam: 0 };
  const io = new EventTarget(), device = new EventTarget();
  const tell = (list) => { while (list.length) { const [d, n] = blePacket(list, pedal.max, 5); list.splice(0, n); io.value = new DataView(d.buffer); io.dispatchEvent(new Event("characteristicvaluechanged")); } };
  io.startNotifications = async () => io;
  let busy = false;
  io.writeValueWithResponse = async (d) => {
    if (busy) throw new DOMException("GATT operation already in progress.", "NetworkError");
    if (!device.gatt.connected) throw new DOMException("gone", "NetworkError");
    busy = true; await new Promise((r) => setTimeout(r, 1)); busy = false;
    pedal.sizes.push(d.length);
    bleUnpack(d, (m) => {
      if (m[1] === 21) pedal.nam++;
      else pedal.got.push(m.join(" "));
      if (m[1] === 22) setTimeout(() => tell([[0xBF, 23, 1]]), 5);
      if (m[1] !== 119) return;
      const l = [[0xBF, 118, 4], [0xBF, 34, pedal.max >> 1]], param = (b, p, v) => l.push([0xBF, 99, b], [0xBF, 98, p], [0xBF, 6, v >> 7], [0xBF, 38, v & 127]);
      [17, 5, 18, 4, 0, 0, 0, 0].forEach((id, s) => param(0, 4 + s, id));
      param(5, 0, 1); param(18, 0, 1); [612, 745, 410, 432, 0, 1, 118, 384].forEach((v, p) => param(6, p, v));
      l.push([0xBF, 24, 0]); for (const c of "Octava") l.push([0xBF, 25, c.charCodeAt(0)]); l.push([0xBF, 26, 1]);
      for (let i = 1; i < 15; i++) l.push([0xBF, 24, i], [0xBF, 26, 0]);
      for (let i = 64; i < 80; i++) l.push([0xBF, 24, i], [0xBF, 26, 0]);
      l.push([0xBF, 30, 0], [0xBF, 119, 2]);
      setTimeout(() => tell(l), 5);
    });
  };
  const off = () => { device.gatt.connected = false; device.dispatchEvent(new Event("gattserverdisconnected")); };
  device.name = "Tank-G FX";
  device.gatt = { connected: false, disconnect: off, connect: async () => {
    pedal.connects++;
    if (pedal.fail > 0) { pedal.fail--; throw new DOMException("far away", "NetworkError"); }
    device.gatt.connected = true;
    return { getPrimaryService: async (u) => ({ getCharacteristic: async (c) => { if (!/^03b80e5a/.test(u) || !/^7772e5db/.test(c)) throw new Error("uuid"); return io; } }) };
  } };
  pedal.drop = off;
  Object.defineProperty(Navigator.prototype, "bluetooth", { value: { requestDevice: async (o) => { pedal.asked = o; return device; } }, configurable: true });
}
const server = createServer((q, r) => { r.setHeader("content-type", "text/html"); r.end(html); }).listen(0, "127.0.0.1");
await new Promise((r) => server.once("listening", r));
const browser = await chromium.launch(), shots = process.argv[2];
try {
  const ctx = await browser.newContext({ locale: "es-ES", viewport: { width: 390, height: 780 }, deviceScaleFactor: 2, hasTouch: true, isMobile: true });
  const page = await ctx.newPage(), errors = [];
  page.on("pageerror", (e) => errors.push(e.message));
  await page.addInitScript(fakeBluetooth);
  await page.goto(`http://127.0.0.1:${server.address().port}/`);
  const status = (re) => page.waitForFunction((s) => new RegExp(s).test(document.getElementById("status").textContent), re.source, { timeout: 15000 });
  assert.equal(await page.isVisible("#connect-ble"), false);
  await page.tap("#connect");
  await status(/estado leído/);
  assert.match(await page.textContent("#preset-bar"), /1 · Octava/);
  assert.equal(await page.evaluate(() => out.max), 182);
  assert.equal(await page.evaluate(() => pedal.sizes[0] <= 20), true);
  console.log("connects with Bluetooth alone and reads the state");
  for (const t of ["chain", "presets", "models", "irs", "switches", "tuner", "system"]) {
    await page.tap(`nav [data-tab="${t}"]`);
    const wide = await page.evaluate(() => document.documentElement.scrollWidth - innerWidth);
    assert.ok(wide <= 0, t + " is " + wide + " px too wide");
    if (shots) await page.screenshot({ path: path.join(shots, `movil-${t}.png`) });
  }
  await page.tap('nav [data-tab="chain"]');
  await page.evaluate(() => { pedal.got.length = 0; });
  await page.tap('.block[data-id="18"] .foot .toggle');
  const got = () => page.evaluate(() => pedal.got.filter((m) => !m.startsWith("191 32 ")).slice(0, 4));    // (the panel asks for its view every second)
  await page.waitForFunction(() => pedal.got.filter((m) => !m.startsWith("191 32 ")).length >= 4);
  assert.deepEqual(await got(), ["191 99 18", "191 98 0", "191 6 0", "191 38 0"]);
  console.log("a change reaches the pedal");
  await page.evaluate(() => sendModel(Array.from({ length: 1871 }, (_, i) => Math.sin(i)), () => {}));
  assert.equal(await page.evaluate(() => pedal.nam), 9355);
  assert.ok(await page.evaluate(() => Math.max(...pedal.sizes)) <= 182);
  console.log("a capture arrives whole, one write at a time");
  await page.evaluate(() => { pedal.fail = 1; pedal.connects = 0; pedal.drop(); });
  await page.waitForFunction(() => pedal.connects >= 2 && out, null, { timeout: 15000 });
  await status(/estado leído/);
  console.log("comes back by itself after the link drops");
  await page.tap("#connect");
  await status(/está libre/);
  await page.waitForTimeout(1800);
  assert.equal(await page.evaluate(() => !!out), false);
  console.log("«Desconectar» stays disconnected");
  assert.deepEqual(errors, []);
} finally { await browser.close(); server.close(); }
console.log("ok");
