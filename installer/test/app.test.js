// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The installer's window against a simulated pedal: MIDI in the page, the bootloader in fake-disk.js.
//   node test/app.test.js [folder for screenshots]      (after prepare.js; on a computer without a screen, with xvfb-run)
"use strict";
const assert = require("node:assert/strict"), fs = require("node:fs"), os = require("node:os"), path = require("node:path");
const { _electron } = require("playwright-core");
const J = require("../flash/jl.js"), { factory } = require("./pedals.js");

function fakeMidi() {
  const access = { outputs: new Map(), inputs: new Map() };
  window.plug = (name) => access.outputs.set(name, { name, state: "connected", open: async () => {}, close: async () => {},
    send: (m) => { if (m.join() === "240,34,36,53,125,247") window.softKey(name); } });
  window.unplug = () => access.outputs.clear();
  Object.defineProperty(Navigator.prototype, "requestMIDIAccess", { value: async () => access, configurable: true });
}

(async () => {
  const shots = process.argv[2], dir = fs.mkdtempSync(path.join(os.tmpdir(), "tank-fx-app-")), FLASH = path.join(dir, "flash");
  // every text is in every language
  const TEXT = new Function(fs.readFileSync(path.join(__dirname, "..", "page", "text.js"), "utf8") + "; return TEXT")();
  assert.deepEqual(Object.keys(TEXT.en), Object.keys(TEXT.es));
  for (const m of fs.readFileSync(path.join(__dirname, "..", "page", "app.js"), "utf8").matchAll(/(?:tr|button)\("(\w+)"/g)) assert(m[1] + (m[1] === "ph_" ? "boot" : "") in TEXT.es, m[1]);

  const app = await _electron.launch({ args: [...(process.getuid && process.getuid() === 0 ? ["--no-sandbox", "--disable-gpu"] : []), "--user-data-dir=" + dir, path.join(__dirname, "..")],
                                       env: { ...process.env, TANKFX_TEST: __dirname, FAKE_FLASH: FLASH } });
  let timer;
  try {
    const page = await app.firstWindow(), errors = [];
    page.on("pageerror", (e) => errors.push(e.message));
    const real = await page.evaluate(() => navigator.requestMIDIAccess({ sysex: true }).then(() => "ok", (e) => e.name));
    console.log("system MIDI:", real);
    assert.doesNotMatch(real, /NotAllowed|Security/);

    await page.exposeFunction("softKey", async () => { await page.evaluate(() => window.unplug()); fs.writeFileSync(FLASH + ".boot", "rom"); });
    await app.context().addInitScript(fakeMidi);
    await page.evaluate(() => localStorage.setItem("lang", "es"));
    await page.reload();
    const name = () => { const f = J.identify(fs.readFileSync(FLASH)); return f.kind === "ours" ? `Tank-${f.model} FX MIDI 1` : `TANK-${f.model}v2 MIDI 1`; };
    const connect = async (flash) => { if (flash) fs.writeFileSync(FLASH, flash); await page.evaluate((n) => { window.unplug(); window.plug(n); }, name()); };
    let booted = false;                            // the pedal comes back by itself, after a moment, when it leaves the bootloader
    timer = setInterval(() => { const b = fs.existsSync(FLASH + ".boot"); if (booted && !b) setTimeout(() => connect().catch(() => {}), 1000); booted = b; }, 100);
    const see = (text) => page.getByText(text, { exact: false }).first().waitFor({ timeout: 8000 });
    const click = (key) => page.click(`button[data-key=${key}]`);
    const shot = async (n) => { if (shots) await page.screenshot({ path: path.join(shots, n + ".png") }); };

    await see("Instala Tank FX en tu pedal"); await shot("1-preparar");
    await page.evaluate(() => { WAIT.help = 500; });
    await click("start"); await see("Aún no aparece ningún pedal"); await shot("2-buscando");
    await page.evaluate(() => window.plug("Tank-G UltraRig MIDI 1")); await see("Este pedal lleva UltraRig");
    await page.evaluate(() => window.plug("TANK-Gv2 MIDI 1")); await see("Hay más de un pedal conectado");
    await page.evaluate(() => { window.unplug(); window.plug("TANK-G MIDI 1"); }); await see("Este pedal no es compatible");
    assert(await page.isDisabled("button.primary"));

    const g = factory("G", "0123456789");
    await connect(g); await see("Lleva el firmware de fábrica"); await shot("3-encontrado");
    await click("install"); await see("Tank FX está instalado"); await see("Copia guardada: Tank-G v2 factory 099"); await shot("5-listo");
    assert.equal(J.identify(fs.readFileSync(FLASH)).kind, "ours");

    // back to factory; the write fails once
    await click("start_over"); await click("to_factory"); await see("Lleva Tank FX"); await click("next");
    await see("Tank-G v2, firmware de fábrica 099"); await shot("6-volver");
    fs.writeFileSync(FLASH + ".fault", "50");
    await click("do_restore"); await see("La escritura no ha terminado"); await shot("4-reintentar");
    await click("write_again"); await see("vuelve a estar de fábrica");
    assert(fs.readFileSync(FLASH).equals(g));

    // a Tank-B with our firmware and no backup, in English: asks, and cancelling leaves it as it was
    const b = J.installImage(fs.readFileSync(path.join(__dirname, "..", "assets", "tankb_fx.bin")), factory("B")).image;
    factory("B").copy(b, J.APP_END, J.APP_END); b[0x90000] = 7;
    await page.selectOption("#lang", "en");
    await click("start_over"); await click("start"); await connect(b); await see("It already runs Tank FX");
    await click("update"); await see("There is no factory backup of this pedal"); await shot("7-no-backup-en");
    await click("ask_stop"); await see("You cancelled the install");
    assert(fs.readFileSync(FLASH).equals(b));
    await click("retry"); await see("There is no factory backup"); await click("ask_go"); await see("You already had this version");
    assert.deepEqual(errors, []);
    console.log("app.test: ok");
  } finally { clearInterval(timer); await app.close(); fs.rmSync(dir, { recursive: true, force: true }); }
})().catch((e) => { console.error(e); process.exit(1); });
