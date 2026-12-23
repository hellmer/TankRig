// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// For the editor's tests: the editor in Chromium against the firmware's own store and protocol, compiled for the computer
// (tests/pedal_sim.c); PEDAL=Tank-B: under that pedal's name. Needs gcc with -m32, and playwright.
import assert from "node:assert/strict";
import { execFileSync, spawn } from "node:child_process";
import { mkdtempSync, readFileSync, readdirSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { createRequire } from "node:module";
import { tmpdir } from "node:os";
import path from "node:path";
export const root = path.resolve(import.meta.dirname, ".."), tmp = mkdtempSync(path.join(tmpdir(), "presets-"));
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
    const port = () => ({ name: window.pedalName + " FX MIDI 1", state: "connected", close: () => Promise.resolve() }), input = port(), output = port();
    let queue = [];
    output.send = (m) => { if (!queue.length) queueMicrotask(() => { toPedal(queue); queue = []; }); queue.push(m[1], m[2]); };
    window.fromPedal = (bytes) => { for (const data of messages(bytes)) if (input.onmidimessage) input.onmidimessage({ data: window.spoil ? spoil(data) : data }); };
    const access = { inputs: new Map([["i", input]]), outputs: new Map([["o", output]]) };
    Object.defineProperty(Navigator.prototype, "requestMIDIAccess", { value: async () => access, configurable: true });
    return;
  }
  delete Navigator.prototype.requestMIDIAccess;
  const io = new EventTarget(), device = Object.assign(new EventTarget(), { name: window.pedalName + " FX" });
  io.startNotifications = async () => io;
  io.writeValueWithResponse = async (d) => { const l = []; bleUnpack(d, (m) => l.push(m[1], m[2])); await toPedal(l); };
  window.fromPedal = (bytes) => { const l = messages(bytes); while (l.length) { const [d, n] = blePacket(l, 182, 5); l.splice(0, n); io.value = new DataView(d.buffer); io.dispatchEvent(new Event("characteristicvaluechanged")); } };
  device.gatt = { connected: false, disconnect() { this.connected = false; }, connect: async () => { device.gatt.connected = true; return { getPrimaryService: async () => ({ getCharacteristic: async () => io }) }; } };
  Object.defineProperty(Navigator.prototype, "bluetooth", { value: { requestDevice: async () => device }, configurable: true });
}

const server = createServer((q, r) => { r.setHeader("content-type", "text/html"); r.end(html); }).listen(0, "127.0.0.1");
await new Promise((r) => server.once("listening", r));
const browser = await chromium.launch(), open = [];
export const errors = [];                                    // (of the pages)
export async function editor(ble, options) {
  const p = pedal(ble), ctx = await browser.newContext({ locale: "es-ES", deviceScaleFactor: 2, acceptDownloads: true, ...options }), page = await ctx.newPage();
  open.push(p);
  page.on("pageerror", (e) => errors.push(e.message));
  await page.exposeFunction("toPedal", (l) => { p.stdin.write(Buffer.from(l)); });
  await page.addInitScript((n) => { window.pedalName = n; }, process.env.PEDAL || "Tank-G");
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
  assert.ok((await page.textContent("#status")).includes(process.env.PEDAL || "Tank-G"));
  return page;
}
export const said = (page, re) => page.waitForFunction((s) => new RegExp(s).test(document.querySelector(".file-state")?.textContent), re.source, { timeout: 60000 });
export const names = (page) => page.evaluate(() => ({ presets: presets.filter(Boolean), models: models.filter(Boolean), irs: irs.filter(Boolean) }));
export const load = async (page, file) => { const [c] = await Promise.all([page.waitForEvent("filechooser"), page.click("#preset-files .open")]); await c.setFiles(file); };
export const download = async (page, click) => { const [d] = await Promise.all([page.waitForEvent("download", { timeout: 60000 }), page.click(click)]); const f = path.join(tmp, d.suggestedFilename()); await d.saveAs(f); return f; };
export const settle = (page) => page.waitForFunction(() => !pedalBusy);
// what the pedal plays: the chain and the parameters of its blocks
export const playing = (page) => page.evaluate(() => JSON.stringify([state[0].slice(4, 12), ...[1, 2, 3, 4, 5, 9, 10, 16, 17, 18, 19, 20, 21, 22].map((b) => state[b]), state[8].slice(0, 12)]));
export const piece = (page, id) => page.evaluate(async (i) => [...await readPiece(i, "x", () => {})], id);
export async function finish() { for (const p of open) p.stdin.end(); await browser.close(); server.close(); }
