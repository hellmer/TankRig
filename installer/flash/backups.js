// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 TankRig contributors
// The folder of flash backups. What each one is comes from the file itself, never from its name.
"use strict";
const fs = require("node:fs"), path = require("node:path");
const { FLASH_SIZE, sha256, identify, samePedal } = require("./jl.js");

const two = (n) => String(n).padStart(2, "0");
const stamp = (d) => `${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())} ${two(d.getHours())}${two(d.getMinutes())}${two(d.getSeconds())}`;

class Backups {
  // dir: where new ones go; older: folders of earlier versions, only read
  constructor(dir, ...older) { this.dir = dir; this.dirs = [dir, ...older]; this.known = new Map(); }

  // { file, name, date, sha256, model, kind, version }, the newest first; only whole firmwares of a Tank
  list() {
    const all = [], names = [];
    for (const dir of this.dirs) {
      try { for (const name of fs.readdirSync(dir)) names.push([dir, name]); } catch { /* no such folder yet */ }
    }
    for (const [dir, name] of names) {
      const file = path.join(dir, name);
      try {
        const st = fs.statSync(file);
        if (!name.endsWith(".bin") || !st.isFile() || st.size !== FLASH_SIZE) continue;
        const key = `${file} ${st.mtimeMs}`;
        if (!this.known.has(key)) {
          const flash = fs.readFileSync(file), { model, kind, version } = identify(flash);
          this.known.set(key, { file, name, date: st.mtimeMs, sha256: sha256(flash), model, kind, version });
        }
        const b = this.known.get(key);
        if (b.model && (b.kind === "factory" || b.kind === "ours")) all.push(b);
      } catch { /* a file that cannot be read is not a backup */ }
    }
    return all.sort((a, b) => b.date - a.date);
  }

  // keep `flash`, unless it is here already -> its entry, or null if it is not a Tank's firmware
  save(flash) {
    const { model, kind, version } = identify(flash), sum = sha256(flash);
    if (flash.length !== FLASH_SIZE || !model || (kind !== "factory" && kind !== "ours")) return null;
    const have = this.list().find((b) => b.sha256 === sum);
    if (have) return have;
    fs.mkdirSync(this.dir, { recursive: true });
    const file = path.join(this.dir, `Tank-${model} v2 ${kind === "factory" ? "factory " + version : "TankRig"} ${stamp(new Date())} ${sum.slice(0, 6)}.bin`);
    const part = file + ".part", fd = fs.openSync(part, "w");
    try { fs.writeSync(fd, flash); fs.fsyncSync(fd); } finally { fs.closeSync(fd); }
    if (!fs.readFileSync(part).equals(flash)) throw Object.assign(new Error(part), { code: "backup" });
    fs.renameSync(part, file);
    return this.list().find((b) => b.sha256 === sum);
  }

  read(sum) {
    const b = this.list().find((x) => x.sha256 === sum), flash = b && fs.readFileSync(b.file);
    if (!flash || sha256(flash) !== sum) throw Object.assign(new Error("backup not found or changed"), { code: "backup" });
    return flash;
  }

  // the factory firmware of the pedal whose flash is `before`, or null
  factoryFor(before, model) {
    return this.list().find((b) => b.kind === "factory" && b.model === model && samePedal(before, this.read(b.sha256))) || null;
  }
}

module.exports = { Backups };
