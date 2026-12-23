// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// Installs and restores against a simulated bootloader, through the real helper process.
//   node test/flash.test.js      (after prepare.js)
"use strict";
const assert = require("node:assert/strict"), fs = require("node:fs"), os = require("node:os"), path = require("node:path");
const dir = fs.mkdtempSync(path.join(os.tmpdir(), "tank-fx-test-")), FLASH = process.env.FAKE_FLASH = path.join(dir, "flash");
const J = require("../flash/jl.js"), { factory, TOOL } = require("./pedals.js");
const { Helper, command } = require("../flash/client.js"), { Backups } = require("../flash/backups.js"), { run } = require("../flash/job.js");
const { menLi } = require("../flash/loader.js");

const ASSETS = path.join(__dirname, "..", "assets");
const firmware = (m) => fs.readFileSync(path.join(ASSETS, `tank${m.toLowerCase()}_fx.bin`));
const boot = (flash) => { if (flash) fs.writeFileSync(FLASH, flash); fs.writeFileSync(FLASH + ".boot", "rom"); };
const flash = () => fs.readFileSync(FLASH);
const restarted = () => !fs.existsSync(FLASH + ".boot");

(async () => {
  assert.equal(menLi(Buffer.alloc(8)).toString("hex"), "2fa481cc4ec15dea");       // jltech.cipher's
  const backups = new Backups(path.join(dir, "backups"));
  const helper = await Helper.start({ helper: path.join(__dirname, "fake-helper.js") });
  let asked = [], answers = {}, steps = [];
  const go = (task, more = {}) => {
    asked = []; steps = [];
    return run({ helper, backups, firmware, spareTool: TOOL, task, tell: (s) => { if (steps.at(-1) !== s) steps.push(s); },
                 ask: async (q) => { asked.push(q); return typeof answers[q] === "function" ? answers[q]() : answers[q] ?? null; }, ...more });
  };
  const refused = async (code, ...a) => { const f = flash(); await assert.rejects(go(...a), { code }); assert(flash().equals(f), code + ": written"); assert(restarted(), code + ": left in the bootloader"); };

  // a factory Tank-G: the backup is kept, the firmware goes on, everything outside the app area stays
  const g = factory("G", "0123456789"), b = factory("B"), g2 = factory("G", "another one");
  boot(g);
  let r = await go("install", { expect: "G" });
  assert.deepEqual([r.model, r.before, r.same, asked.length, restarted()], ["G", "factory", false, 0, true]);
  assert.deepEqual(steps, ["open", "read", "save", "write", "restart"]);
  const ours = flash();
  assert.equal(J.identify(ours).kind, "ours");
  for (const [lo, hi] of [[0, J.AREA], [J.APP_END, J.FLASH_SIZE]]) assert(ours.subarray(lo, hi).equals(g.subarray(lo, hi)));
  const gFactory = backups.list().find((x) => x.kind === "factory");
  assert.equal(gFactory.model + gFactory.version, "G099");
  assert(backups.read(gFactory.sha256).equals(g));

  // the same firmware again: nothing to write; and with cabinets in the pedal, an update keeps them
  boot();
  assert.equal((await go("install", { expect: "G" })).same, true);
  const cab = flash(); cab.write("TGI1cabinet", J.IR_LO + 0x4000, "latin1"); cab[0x5000] ^= 1;
  boot(cab);
  r = await go("install", { expect: "G" });
  assert.equal(r.cabinets, 1);
  assert.equal(flash().toString("latin1", J.IR_LO + 0x4000, J.IR_LO + 0x4004), "TGI1");

  // what must not happen: another pedal's backup, the other model, a firmware this does not know
  boot(b); await refused("not-its-backup", "restore", { backup: gFactory.sha256 });
  boot(g2); await refused("not-its-backup", "restore", { backup: gFactory.sha256 });
  boot(b); await refused("model", "install", { expect: "G" });
  boot(factory("X")); await refused("other", "install");

  // back to the factory firmware
  boot(ours);
  await go("restore", { backup: gFactory.sha256, expect: "G" });
  assert(flash().equals(g));

  // a Tank-B that has our firmware and no factory backup: it asks first
  const bOurs = Buffer.from(b); J.installImage(firmware("B"), b).image.copy(bOurs, J.AREA, J.AREA, J.APP_END);
  bOurs[0x90000] = 7;                              // (something of its owner's)
  boot(bOurs);
  for (const x of backups.list()) if (x.model === "B") fs.rmSync(x.file);
  await refused("cancelled", "install"); assert.deepEqual(asked, ["no-factory"]);

  // the write fails half way: it asks, writes again, and ends well. Given up, the broken pedal can still be installed on
  boot(b);
  fs.writeFileSync(FLASH + ".fault", "200"); answers = { retry: true };
  await go("install"); assert.deepEqual(asked, ["retry"]);
  assert.equal(J.identify(flash()).kind + J.identify(flash()).model, "oursB");
  boot(b);
  fs.writeFileSync(FLASH + ".fault", "200"); answers = {};
  await assert.rejects(go("install"), { code: "unfinished" });
  assert.deepEqual(J.identify(flash()).kind + J.identify(flash()).model, "brokenB");
  r = await go("install"); assert.deepEqual([r.before, r.model, r.saved, asked.length], ["broken", "B", null, 0]);
  const blank = flash(); blank.fill(0xFF, J.AREA, 0xBE000);
  boot(blank); await refused("cancelled", "install"); assert.deepEqual(asked, ["which"]);
  boot(blank); answers = { which: "B" }; await go("install"); assert.equal(J.identify(flash()).model, "B");

  await assert.rejects(helper.open(), { code: "none" });
  helper.close();

  // how the other systems start the helper
  let [cmd, args] = command("darwin", "/Applications/Tank FX.app/Contents/MacOS/Tank FX", "/tmp/a'b/s", []);
  assert.equal(cmd, "/usr/bin/osascript");
  assert.match(args[1], /with administrator privileges$/);
  assert(args[1].includes("'/tmp/a'\\\\''b/s'"), args[1]);
  [cmd, args] = command("win32", "C:\\Users\\O'Neil\\Tank FX.exe", "\\\\.\\pipe\\x", []);
  assert(args.at(-1).includes("-FilePath 'C:\\Users\\O''Neil\\Tank FX.exe' -ArgumentList '\"--flash-helper=\\\\.\\pipe\\x\"' -Verb RunAs"), args.at(-1));
  fs.rmSync(dir, { recursive: true });
  console.log("flash.test: ok");
})().catch((e) => { console.error(e); process.exit(1); });
