// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 David Hilowitz, tankg-fw contributors
// The pedal in the chip's ROM bootloader (WL82 UBOOT1.00): tools/gx_flash.py's Pedal, over a transport with
// execute(cdb, { out } | { in: length }) -> Buffer. The protocol and the RAM loader are jl-uboot-tool's (MIT, Copyright (c)
// 2023 Andrey Grigoryev), the upload follows MvaveFM1Unbricker (MIT, Copyright (c) 2026 Michael P Jones).
"use strict";
const { FLASH_SIZE, AREA, KEY_MAC, PAGE, SECTOR, BLOCK, CHIP_KEY, sha256, crc16 } = require("./jl.js");

const LOADER_AT = 0x01C02000, LOADER_SHA256 = "d41da6126760c9d66660bcc0cac8d27d221806c5e369a8036921efe68dca5376";
const FLASH_ID = 0x856014, MAILBOX = 0x01C7FD80, MAILBOX_LEN = 0x80;
const MENGLI = Buffer.from("c3cfc0e8ced2b0aec4e3a3acd3f1c1d6", "hex");      // «孟黎我爱你，玉林» in GB2312

class PedalError extends Error {
  constructor(code, message) { super(message); this.code = code; }
}

function menLi(data) {
  const out = Buffer.from(data);
  let crc = crc16([0xFF, 0xFF], 0xFFFF);
  for (let i = 0; i < out.length; i++) {
    crc = crc16([MENGLI[i % MENGLI.length]], crc);
    out[i] ^= crc & 0xFF;
  }
  return out;
}

function cdb(cmd, ...fields) {                       // fields: [value, bytes], big-endian; the rest is 0xFF
  const c = Buffer.alloc(16, 0xFF);
  c.writeUInt16BE(cmd, 0);
  let at = 2;
  for (const [value, bytes] of fields) { c.writeUIntBE(value, at, bytes); at += bytes; }
  return c;
}
const withData = (cmd, addr, data) => {
  const crc = crc16(data);
  return cdb(cmd, [addr, 4], [data.length, 2], [0, 1], [(crc & 0xFF) << 8 | crc >> 8, 2]);
};

class Pedal {
  constructor(transport) { this.t = transport; this.io = 512; }

  async command(cmd, ...fields) {
    const r = await this.t.execute(cdb(cmd, ...fields), { in: 16 });
    if (r.length < 2 || r.readUInt16BE(0) !== cmd) throw new PedalError("usb", "unexpected reply to 0x" + cmd.toString(16));
    return r.subarray(2);
  }

  async chipKey() { const r = await this.command(0xFC09, [0xAC6900, 4]); return menLi(Buffer.from([r[5], r[4]])).readUInt16LE(0); }

  // start jl-uboot-tool's loader in the pedal's RAM (or find the one an earlier session left) and check the chip
  async start(blob) {
    let key = await this.chipKey().catch(() => null);
    if (key === null) {
      if (sha256(blob) !== LOADER_SHA256) throw new PedalError("internal", "unexpected wl82 loader");
      for (let off = 0; off < blob.length; off += 512) {
        const block = blob.subarray(off, off + 512);        // (the chip deciphers what it is sent, and the file is ciphered)
        await this.t.execute(withData(0xFB06, LOADER_AT + off, block), { out: block });
      }
      await this.command(0xFB08, [LOADER_AT, 4], [1, 2]);
      key = await this.chipKey();
    }
    const id = (await this.command(0xFC0A)).readUInt32LE(2);
    if (key !== CHIP_KEY || id !== FLASH_ID) {
      throw new PedalError("chip", `chip key 0x${key.toString(16)}, flash 0x${id.toString(16)}: not a pedal this program knows`);
    }
    const size = await this.command(0xFC14).then((r) => r.readUInt32BE(0), () => 512);
    this.io = Math.max(16, Math.min(size, 0x8000));
  }

  async read(addr, n, progress = () => {}) {
    const out = Buffer.alloc(n);
    for (let at = 0; at < n;) {
      const k = Math.min(n - at, this.io), d = await this.t.execute(cdb(0xFD05, [addr + at, 4], [k, 2]), { in: k });
      if (d.length !== k) throw new PedalError("usb", "short read at 0x" + (addr + at).toString(16));
      d.copy(out, at);
      at += k;
      progress(at / n);
    }
    return out;
  }

  async readTwice(progress = () => {}) {
    const a = await this.read(0, FLASH_SIZE, (f) => progress(f / 2));
    const b = await this.read(0, FLASH_SIZE, (f) => progress(0.5 + f / 2));
    if (!a.equals(b)) throw new PedalError("unstable", "two reads of the flash differ");
    return a;
  }

  // make flash [AREA, end) equal to image's, and read it back. Never the boot head nor the factory key area.
  async program(image, end, progress = () => {}) {
    if (image.length !== FLASH_SIZE || end <= AREA || end > KEY_MAC || end % SECTOR) throw new PedalError("internal", "bad range");
    const size = end - AREA;
    for (let a = AREA; a < end;) {
      const block = a % BLOCK === 0 && end - a >= BLOCK;
      await this.command(block ? 0xFB00 : 0xFB01, [a, 4]);
      a += block ? BLOCK : SECTOR;
      progress(0.25 * (a - AREA) / size);
    }
    for (let a = AREA; a < end; a += PAGE) {
      const page = image.subarray(a, a + PAGE);
      if (!page.every((b) => b === 0xFF)) await this.t.execute(withData(0xFB04, a, page), { out: page });
      if (!(a % SECTOR)) progress(0.25 + 0.55 * (a - AREA) / size);
    }
    const back = await this.read(AREA, size, (f) => progress(0.8 + 0.2 * f));
    if (!back.equals(image.subarray(AREA, end))) throw new PedalError("verify", "what was read back is not what was written");
  }

  // the stock firmware's soft key leaves «usb_update_mode» in RAM, and the boot loader would obey it again: clear it
  async restart() {
    const zeros = Buffer.alloc(MAILBOX_LEN);
    await this.t.execute(withData(0xFB06, MAILBOX, zeros), { out: zeros }).catch(() => {});
    await this.command(0xFC0C, [1, 4]).catch(() => {});       // (the chip resets before it replies)
  }
}

module.exports = { Pedal, PedalError, menLi };
