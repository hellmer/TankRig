// SPDX-License-Identifier: MPL-2.0
// A pedal in its bootloader, simulated: the flash is the file $FAKE_FLASH, and the pedal is there while $FAKE_FLASH.boot is.
// $FAKE_FLASH.fault: a write that fails after so many pages (once).
"use strict";
const fs = require("node:fs"), assert = require("node:assert/strict");
const { crc16 } = require("../flash/jl.js");
const FLASH = process.env.FAKE_FLASH, BOOT = FLASH + ".boot", FAULT = FLASH + ".fault";

class Disk {
  constructor() { this.f = fs.readFileSync(FLASH); this.pages = 0; }
  get running() { return fs.readFileSync(BOOT, "utf8") === "loader"; }
  save() { fs.writeFileSync(FLASH, this.f); }
  async execute(cdb, { out, in: n }) {
    const cmd = cdb.readUInt16BE(0), a = cdb.readUInt32BE(2);
    assert.equal(cdb.length, 16);
    const reply = (...b) => { const r = Buffer.alloc(16); r.writeUInt16BE(cmd); Buffer.from(b).copy(r, 2); return r; };
    if (out) { assert.equal(cdb.readUInt16BE(6), out.length); assert.equal(cdb.readUInt16LE(9), crc16(out)); }
    if (cmd === 0xFB06) return Buffer.alloc(0);                                   // write memory
    if (cmd === 0xFB08) { fs.writeFileSync(BOOT, "loader"); return reply(); }     // jump
    if (!this.running) throw new Error("the ROM does not know this command");
    if (cmd === 0xFC09) return reply(0, 0, 0, 0, 0x3C, 0x20);   // the key 0x980F as jl-uboot-tool reads it
    if (cmd === 0xFC0A) return reply(3, 0, 0x14, 0x60, 0x85, 0);
    if (cmd === 0xFC14) return reply(0, 0, 0x40, 0);
    if (cmd === 0xFD05) return Buffer.from(this.f.subarray(a, a + n));
    if (cmd === 0xFB00 || cmd === 0xFB01) {
      const size = cmd === 0xFB00 ? 0x10000 : 0x1000;
      assert(a % size === 0 && a >= 0x4000 && a + size <= 0xFF000);
      this.f.fill(0xFF, a, a + size); this.save();
      return reply();
    }
    if (cmd === 0xFB04) {
      assert(a >= 0x4000 && a + out.length <= 0xFF000 && this.f.subarray(a, a + out.length).every((b) => b === 0xFF));
      if (fs.existsSync(FAULT) && ++this.pages > Number(fs.readFileSync(FAULT))) { fs.rmSync(FAULT); this.save(); throw Object.assign(new Error("unplugged"), { code: "usb" }); }
      out.copy(this.f, a);
      return Buffer.alloc(0);
    }
    if (cmd === 0xFC0C) { this.save(); fs.rmSync(BOOT); return reply(); }
    throw new Error("unknown command " + cmd.toString(16));
  }
  async close() {}
}
module.exports = { find: () => fs.existsSync(BOOT) ? ["pedal"] : [], open: () => new Disk() };
