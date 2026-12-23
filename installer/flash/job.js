// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// An install or a restore from beginning to end, with the pedal already in its bootloader: read the whole flash, keep a
// backup, check that what is about to be written belongs on this pedal, write, read back, restart.
"use strict";
const { APP_END, AREA, KEY_MAC, identify, installImage, samePedal } = require("./jl.js");
const { PedalError } = require("./loader.js");

// tell(step, fraction): "open" | "read" | "save" | "write" | "restart".  ask(question, details) -> the person's answer:
//   "which": the firmware is broken and does not say which pedal it is -> "G" | "B" | null
//   "no-factory": there is no factory backup of this pedal, and reading it now does not give one -> true to go on
//   "retry": the write failed; the pedal waits in its loader as long as it has power -> true to write again
// expect: the model the pedal's USB name gave, if it was seen running.
async function run(job) {
  job.tell("open", 0);
  await job.helper.open();
  const state = { written: false };
  try { return await work(job, state); } catch (e) {
    if (!state.written) await job.helper.restart().catch(() => {});      // untouched: back to the firmware it had
    throw e;
  }
}

async function work({ helper, backups, firmware, spareTool, task, backup, expect = null, tell, ask }, state) {
  tell("read", 0);
  const before = await helper.read((f) => tell("read", f)), found = identify(before);
  if (found.kind === "other") throw new PedalError("other", "the firmware on the pedal is not a Tank v2's");
  let model = found.model;
  if (!model) model = expect || await ask("which", {});
  if (!model) throw new PedalError("cancelled", "nothing written");
  if (expect && model !== expect) throw new PedalError("model", `USB says Tank-${expect}, the flash says Tank-${model}`);

  tell("save", 0);
  const saved = backups.save(before);              // (null: the firmware there is broken)
  let image, end, cabinets = 0;
  if (task === "restore") {
    image = backups.read(backup);
    end = KEY_MAC;
    const what = identify(image);
    if (what.model !== model || !samePedal(before, image)) throw new PedalError("not-its-backup", "the backup is another pedal's");
  } else {
    if (!backups.factoryFor(before, model) && !await ask("no-factory", { model })) throw new PedalError("cancelled", "nothing written");
    ({ image, end, cabinets } = installImage(firmware(model), before, spareTool));
    if (identify(image).model !== model) throw new PedalError("internal", "the firmware is not this pedal's");
  }

  const same = before.subarray(AREA, end).equals(image.subarray(AREA, end));
  while (!same) {
    tell("write", 0);
    state.written = true;
    try { await helper.program(image, end, (f) => tell("write", f)); break; } catch (e) {
      if (!await ask("retry", { code: e.code, message: e.message })) throw new PedalError("unfinished", e.message);
      await helper.open().catch(() => {});           // (if it cannot be opened, the write fails and asks again)
    }
  }
  tell("restart", 0);
  await helper.restart();
  return { model, before: found.kind, same, saved: saved && saved.name, cabinets, end: end === KEY_MAC ? KEY_MAC : Math.min(end, APP_END) };
}

module.exports = { run };
