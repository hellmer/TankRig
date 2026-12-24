// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The desktop app against a simulated pedal: it connects by itself, reads the state, sends a change, survives the
// pedal going away and coming back, and lets go of the MIDI ports on «Desconectar».
//   node test/app.test.js [packaged executable] [screenshot.png]
"use strict";
const assert = require("node:assert/strict"), path = require("node:path");
const { _electron } = require("playwright-core");

// runs in the page before its own script: a pedal behind navigator.requestMIDIAccess, controlled through window.pedal
function fakePedal() {
  const port = (name) => ({ name, state: "connected", open: true, close() { this.open = false; return Promise.resolve(); } });
  const input = port("Tank-G FX MIDI 1"), output = port("Tank-G FX MIDI 1"), other = port("Midi Through");
  const access = { inputs: new Map([["x", other], ["i", input]]), outputs: new Map([["x", other], ["o", output]]) };
  const pedal = window.pedal = { sent: [], deaf: 0, input, output };
  const tell = (cc, v) => input.onmidimessage && input.onmidimessage({ data: [0xBF, cc, v] });
  const param = (b, p, v) => { tell(99, b); tell(98, p); tell(6, v >> 7); tell(38, v & 127); };
  // the chain as the firmware keeps it: a block that is in another slot swaps, 0 empties
  const slots = pedal.slots = [17, 5, 18, 4, 0, 0, 0, 0], rx = [0, 0, 0];
  pedal.thrown = [];                                         // blocks another one was put over
  pedal.par = [0, 0, 84, 84, 0];                             // the parallel paths, block 9
  output.send = (m) => {
    pedal.sent.push(m.join(" "));
    if (m[1] === 38 && rx[0] === 9) pedal.par[rx[1]] = rx[2] << 7 | m[2];
    if (m[1] === 99) rx[0] = m[2]; else if (m[1] === 98) rx[1] = m[2]; else if (m[1] === 6) rx[2] = m[2];
    else if (m[1] === 38 && rx[0] === 0 && rx[1] >= 4) {
      const s = rx[1] - 4, id = rx[2] << 7 | m[2], t = id ? slots.indexOf(id) : -1;
      if (t >= 0) slots[t] = slots[s]; else if (id && slots[s]) pedal.thrown.push(slots[s]);
      slots[s] = id;
    }
    if (m[1] !== 119 || m[2] !== 1) return;
    if (pedal.deaf > 0) { pedal.deaf--; return; }           // (just started: misses the request)
    setTimeout(() => {
      tell(118, 4);
      slots.forEach((id, s) => param(0, 4 + s, id));
      param(5, 0, 1); param(5, 1, 36);
      if (!pedal.old) pedal.par.forEach((v, p) => param(9, p, v));
      [612, 745, 410, 432, 0, 1, pedal.used || 118, 392].forEach((v, p) => param(6, p, v));
      [[17, 47, 4], [5, 13, 98], [18, 48, 31], [4, 12, 455]].forEach(([, p, v]) => param(6, p, v));
      tell(24, 0); for (const c of "Octava") tell(25, c.charCodeAt(0)); tell(26, 1);
      tell(30, 0); tell(35, 127); tell(119, 2);
    }, 10);
  };
  pedal.plug = (state) => { for (const p of [input, output]) { p.state = state; if (access.onstatechange) access.onstatechange({ port: p }); } };
  Object.defineProperty(Navigator.prototype, "requestMIDIAccess", { value: async () => access, configurable: true });
}

// words that are the same in every language
const SAME = ["Tank-G FX", "Mute", "CPU", "Presets", "Knobs", "Bluetooth", "Overdrive", "Tube Screamer", "Delay", "Reverb", "NAM", "Pitch", "Lo-fi", "Fuzz",
              "Drive", "Decay", "Predelay", "Cents", "Bits", "ON", "OFF", "Big Muff", "Fuzz Face"];

(async () => {
  const [exe, shot] = process.argv.slice(2);
  const sandbox = process.platform === "linux" && (process.env.CI || process.getuid() === 0) ? ["--no-sandbox"] : [];
  const app = await _electron.launch(exe ? { executablePath: path.resolve(exe), args: sandbox }
                                         : { args: [...sandbox, path.join(__dirname, "..")] });
  const errors = [];
  try {
    const page = await app.firstWindow();
    page.on("pageerror", (e) => errors.push(e.message));
    const status = (re) => page.waitForFunction((s) => new RegExp(s).test(document.getElementById("status").textContent), re.source, { timeout: 15000 });

    // the system's real MIDI, where this machine has one: never «no permission»
    const real = await page.evaluate(() => navigator.requestMIDIAccess().then(() => "ok", (e) => e.name + ": " + e.message));
    console.log("system MIDI:", real);
    assert.doesNotMatch(real, /NotAllowed|Security/);
    if (process.platform !== "linux") assert.equal(real, "ok");

    await app.context().addInitScript(fakePedal);
    await page.evaluate(() => localStorage.setItem("tankg-lang", "es"));
    await page.reload();
    await status(/estado leído/);
    await page.waitForFunction(() => document.querySelector('.block[data-id="17"]'));   // (drawn on the next frame)
    assert.deepEqual(await page.$$eval(".block .name", (n) => n.map((x) => x.textContent)), ["Puerta de ruido", "Pitch", "Fuzz", "NAM"]);
    assert.match(await page.textContent("#preset-bar"), /1 · Octava/);
    if (shot) await page.screenshot({ path: shot });
    console.log("connects by itself and reads the state");

    await page.evaluate(() => { pedal.sent.length = 0; });
    await page.click('.block[data-id="18"] .foot .toggle');
    await page.waitForFunction(() => pedal.sent.length >= 4);
    assert.deepEqual(await page.evaluate(() => pedal.sent.slice(0, 4)), ["191 99 18", "191 98 0", "191 6 0", "191 38 1"]);
    console.log("a change reaches the pedal");

    // the list has every block; one dropped on the second place goes in there and throws none out
    assert.equal(await page.locator(".lib").count(), 11);
    const chain = () => page.evaluate(() => pedal.slots.join(" "));
    await page.dragAndDrop('.lib[data-lib="19"]', '.block[data-id="5"]');
    assert.equal(await chain(), "17 19 5 18 4 0 0 0");
    await page.dragAndDrop('.block[data-id="4"]', '.block[data-id="17"]');
    assert.equal(await chain(), "4 17 19 5 18 0 0 0");
    await page.click('.lib[data-lib="1"]');
    assert.equal(await chain(), "4 17 19 5 18 1 0 0");
    await page.click('.block[data-id="19"] .rm');
    assert.equal(await chain(), "4 17 5 18 1 0 0 0");
    assert.deepEqual(await page.evaluate(() => pedal.thrown), []);
    console.log("blocks go in by a click or a drag, move and come out");

    // the parallel paths: the pedal gets the slots in each
    const par = () => page.evaluate(() => pedal.par.join(" "));
    await page.click('.block[data-id="5"] .name');
    await page.click("#split");
    assert.equal(await chain() + " / " + await par(), "4 17 5 18 1 0 0 0 / 4 0 84 84 0");
    await page.click('.block[data-id="18"] .name');
    await page.click('.where button:text-is("B")');
    assert.equal(await chain() + " / " + await par(), "4 17 5 18 1 0 0 0 / 4 8 84 84 0");
    await page.dragAndDrop('.block[data-id="4"]', '.block[data-id="18"]');
    assert.equal(await chain() + " / " + await par(), "17 5 4 18 1 0 0 0 / 2 12 84 84 0");
    await page.dragAndDrop('.lib[data-lib="19"]', '.chain[data-g="1"] .hole');
    assert.equal(await chain() + " / " + await par(), "17 5 19 4 18 1 0 0 / 6 24 84 84 0");
    await page.click(".inv");
    await page.focus('[data-level="1"] input'); await page.keyboard.press("ArrowUp");
    await page.waitForFunction(() => pedal.par.join(" ") === "6 24 85 84 1");
    if (shot) await page.screenshot({ path: shot.replace(/(\.png)?$/, "-paralelo.png") });
    await page.click('.block[data-id="19"] .rm');
    await page.click('.block[data-id="4"] .name');
    await page.click('.where button:text-is("Antes")');
    assert.equal(await chain() + " / " + await par(), "17 4 5 18 1 0 0 0 / 4 8 85 84 1");
    await page.click("#split");
    assert.equal(await chain() + " / " + await par(), "17 4 5 18 1 0 0 0 / 0 0 85 84 1");
    await page.dragAndDrop('.block[data-id="4"]', '.block[data-id="17"]');
    assert.equal(await chain(), "4 17 5 18 1 0 0 0");
    assert.deepEqual(await page.evaluate(() => pedal.thrown), []);
    console.log("the chain splits in two paths and comes back to one");

    // a knob: the arrow keys, and a drag
    await page.click('.block[data-id="5"] .name');
    const semis = () => page.evaluate(() => state[5][1]);
    await page.focus('.knob[data-p="1"] [role=slider]');
    await page.keyboard.press("ArrowUp");
    assert.equal(await semis(), 37);
    const dial = await page.locator('.knob[data-p="1"] .dial').boundingBox();
    await page.mouse.move(dial.x + 30, dial.y + 30); await page.mouse.down(); await page.mouse.move(dial.x + 30, dial.y - 60, { steps: 5 }); await page.mouse.up();
    assert.equal(await semis(), 48);
    console.log("the knobs turn");

    // the first switch: what acts only while held has its own list, and takes the place of the three gestures
    await page.click('nav [data-tab="switches"]');
    const sw = () => page.evaluate(() => state[8].slice(0, 3).join(" "));
    const shown = () => page.$$eval("#sw0, #sw1, #sw2, #mom0", (l) => l.map((x) => x.value + (x.disabled ? " off" : "")).join(", "));
    await page.selectOption("#sw1", String(9 << 7));           // (a double tap, which a momentary tap clears)
    await page.selectOption("#mom0", String(2 << 7 | 18));
    assert.equal(await sw(), `${2 << 7 | 18} 0 0`);
    assert.equal(await shown(), `0, 0 off, 0 off, ${2 << 7 | 18}`);
    assert.deepEqual(await page.evaluate(() => pedal.sent.filter((m) => !m.startsWith("191 32 ")).slice(-4)), ["191 99 8", "191 98 0", "191 6 2", "191 38 18"]);
    if (shot) await page.screenshot({ path: shot.replace(/(\.png)?$/, "-pedales.png") });
    await page.selectOption("#sw0", String(1 << 7 | 17));      // (a tap again: no longer momentary)
    assert.equal(await shown(), `${1 << 7 | 17}, 0, 0, 0`);
    await page.selectOption("#mom0", String(4 << 7));
    assert.equal(await sw(), `${4 << 7} 0 0`);
    await page.selectOption("#mom0", "0");
    assert.equal(await sw(), "0 0 0");
    console.log("a switch can be momentary");

    // the other languages: chosen in the footer, every text drawn is in the table, and the menu follows
    const menu = () => app.evaluate(({ Menu }) => Menu.getApplicationMenu().items.at(-1).label);
    assert.equal(await menu(), "Ver");
    await page.evaluate(() => {                                // (the texts asked for that the table lacks)
      const real = tr; window.lacking = new Set();
      window.tr = (text, ...args) => { if (lang !== "es" && !Object.hasOwn(LANGS[lang].texts, text)) lacking.add(text); return real(text, ...args); };
    });
    for (const l of await page.evaluate(() => Object.keys(LANGS).filter((k) => k !== "es"))) {
      await page.selectOption("#lang", l);
      for (const t of ["presets", "models", "irs", "switches", "knobs", "lights", "tuner", "system", "chain"]) await page.click(`nav [data-tab="${t}"]`);
      for (const id of await page.$$eval(".block", (b) => b.map((x) => x.dataset.id))) await page.click(`.block[data-id="${id}"] .name`);
      await page.evaluate(() => JSON.stringify(BLOCKS));       // (the names of the blocks that are out too)
      // the messages that did not come up here, from the source: the strings with letters only Spanish has, and what tr() gets
      const source = [...require("node:fs").readFileSync(path.join(__dirname, "../../tools/editor/index.html"), "utf8")
        .split("function tr(")[1].matchAll(/"([^"\n<>=$]*[áéíóúñ¿¡][^"\n=$]*)"|\btr\("([^"\n]*)"/g)].map((m) => m[1] ?? m[2]);
      const lacks = await page.evaluate((all) => [...lacking, ...all.filter((x) => !Object.hasOwn(LANGS[lang].texts, x))], source);
      assert.deepEqual(lacks.filter((x) => !SAME.includes(x)), [], l);
    }
    await page.selectOption("#lang", "en");
    assert.match(await page.textContent("#status"), /state read/);
    assert.equal(await page.textContent("#connect"), "Disconnect");
    assert.equal(await page.textContent('.block[data-id="17"] .name'), "Noise gate");
    assert.equal(await menu(), "View");
    if (shot) { await page.click('nav [data-tab="switches"]'); await page.screenshot({ path: shot.replace(/(\.png)?$/, "-en.png") }); }
    await page.reload();                                       // (kept for the next time)
    await status(/state read/);
    await page.selectOption("#lang", "es");
    await status(/estado leído/);
    assert.equal(await page.textContent('nav [data-tab="switches"]'), "Pedales");
    assert.equal(await menu(), "Ver");
    console.log("the languages change on the spot, complete, and stay");

    for (const t of ["presets", "models", "irs", "switches", "tuner", "system"]) {
      await page.click(`nav [data-tab="${t}"]`);
      assert.equal(await page.locator("section:visible").count(), 1);
    }
    assert.match(await page.textContent("#presets"), /Octava/);
    // a file the page makes is saved (the system asks where: here, answered beforehand)
    const kept = path.join(require("node:fs").mkdtempSync(path.join(require("node:os").tmpdir(), "tankg-")), "a.json");
    await app.evaluate(({ session }, f) => new Promise((ok) => { session.defaultSession.once("will-download", (e, item) => item.setSavePath(f)); ok(); }), kept);
    await page.evaluate(() => saveFile(new File(["{}"], "Octava.tankg.json", { type: "application/json" })));
    for (let i = 0; !require("node:fs").existsSync(kept); i++) { assert.ok(i < 100, "no file"); await page.waitForTimeout(50); }
    console.log("saves a file");
    await page.click('nav [data-tab="chain"]');

    await page.click('.block[data-id="17"] .name');         // (its panel asks for a view every second)
    await page.waitForFunction(() => pedal.sent.includes("191 32 17"));
    await page.evaluate(() => { pedal.plug("disconnected"); pedal.deaf = 1; });
    await status(/desconectado/);
    await page.waitForTimeout(1300);
    await page.evaluate(() => pedal.plug("connected"));
    await status(/estado leído/);
    console.log("comes back after an unplug, with the first request lost");

    await page.click("#connect");
    await status(/está libre/);
    assert.deepEqual(await page.evaluate(() => [pedal.input.open, pedal.output.open]), [false, false]);
    await page.evaluate(() => { pedal.sent.length = 0; pedal.plug("connected"); });
    await page.waitForTimeout(1300);
    assert.equal(await page.evaluate(() => pedal.sent.length), 0);
    await page.click("#connect");
    await status(/estado leído/);
    console.log("«Desconectar» frees the ports and stays disconnected until «Conectar»");
    assert.deepEqual(errors, []);
  } finally { await app.close(); }
  console.log("ok");
})().catch((e) => { console.error(e); process.exit(1); });
