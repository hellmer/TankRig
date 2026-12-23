// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 David Hilowitz, tankg-fw contributors
// JieLi AC791N flash images, as tools/jl_package.py makes them (after fm1_open's sdk/Package.cs, MIT, kagaimiq and
// M-VAVE), and what a Tank's flash says about the pedal it came from.
"use strict";
const { createHash } = require("node:crypto");

const FLASH_SIZE = 0x100000, AREA = 0x4000, KEY_MAC = 0xFF000, PAGE = 0x100, SECTOR = 0x1000, BLOCK = 0x10000;
const ENTRY = 0x02000120, APP_DATA = 0x120, CHIP_KEY = 0x980F;
const USER_SIZE = 536576, BT_SIZE = 4096, MIN_VM = 32768;
const APP_END = 0x7C000, IR_LO = 0x5C000;           // what an install writes; where tankg_fx keeps its cabinets (fx_store.h)
const CFG_TOOL_SHA256 = "276579954f076886a6a7694f65dc71c034a63a2c204b76749065c0ac7b010d1b";   // the AC79 SDK's (gx_pkg.py)

const sha256 = (b) => createHash("sha256").update(b).digest("hex");

function crc16(data, crc = 0) {
  for (const b of data) {
    crc ^= b << 8;
    for (let i = 0; i < 8; i++) crc = (crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1) & 0xFFFF;
  }
  return crc;
}

function cipher(buf, begin, length, state) {
  for (let i = begin; i < begin + length; i++) {
    buf[i] ^= state & 0xFF;
    state = (state << 1 ^ (state & 0x8000 ? 0x1021 : 0)) & 0xFFFF;
  }
}

// the flash controller's cipher over [start, start + length) of the app area
function sfc(buf, start, length) {
  for (let p = 0; p < length; p += 32) cipher(buf, AREA + start + p, Math.min(32, length - p), CHIP_KEY ^ (start + p) >>> 2);
}

function record(img, off, name, crc, address, size, attributes, last, extra) {
  img.fill(0, off, off + 32);
  img.writeUInt16LE(crc, off + 2);
  img.writeUInt32LE(address, off + 4);
  img.writeUInt32LE(size, off + 8);
  img.writeUInt16LE(attributes, off + 12);
  img.writeUInt16LE(last, off + 14);
  img.fill(0xFF, off + 16, off + 32);
  img.write(name, off + 16, "latin1");
  if (name.length < 16) img[off + 16 + name.length] = 0;
  if (extra !== undefined) img.writeUInt32LE(extra, off + 28);
  img.writeUInt16LE(crc16(img.subarray(off + 2, off + 32)), off);
}

// a flash image: `head`'s boot head unchanged, the app area made from `app`, the rest erased
function build(app, tool, head) {
  const imageSize = AREA + APP_DATA + app.length + 383 + 64 + 4095 & ~4095;
  const vmEnd = KEY_MAC - USER_SIZE - BT_SIZE;
  if (imageSize > vmEnd - MIN_VM) throw new Error("the application does not fit");
  const img = Buffer.alloc(FLASH_SIZE, 0xFF);
  head.copy(img, 0, 0, AREA);
  const payload = APP_DATA + app.length + tool.length, end = AREA + payload;
  app.copy(img, AREA + APP_DATA);
  tool.copy(img, AREA + APP_DATA + app.length);
  record(img, AREA + 32, "app.bin", crc16(app), APP_DATA, app.length, 0xFF82, 0);
  record(img, AREA + 64, "cfg_tool.bin", crc16(tool), APP_DATA + app.length, tool.length, 0xFF82, 0);
  record(img, AREA + 96, "VM", 0xFFFF, imageSize, vmEnd - imageSize, 0x8112, 0, MIN_VM);
  record(img, AREA + 128, "PRCT", 0xFFFF, 0, imageSize, 0x8292, 0, 0x45444F43);
  record(img, AREA + 160, "BTIF", 0xFFFF, vmEnd, BT_SIZE, 0x8192, 1, 0x4F545541);
  record(img, AREA, "app_area_head", crc16(img.subarray(AREA + 32, end)), ENTRY, payload, 0xFF83, 0);
  record(img, end + 32, "USER", 0xFFFF, KEY_MAC - USER_SIZE, USER_SIZE, 0x8192, 1, 0x4F545541);
  record(img, end, "EXT_RESERVED", crc16(img.subarray(end + 32, end + 64)), 32, 64, 0xFF93, 1);
  sfc(img, 0, payload + 64);
  return img;
}

// the app area's directory, deciphered -> { records: { name: { address, size } }, buf }: only the records whose checksums hold
function parse(flash) {
  const buf = Buffer.from(flash), head = Buffer.from(buf.subarray(AREA, AREA + 32));
  cipher(head, 0, 32, CHIP_KEY);
  const payload = head.readUInt32LE(8), records = {};
  if (head.readUInt16LE(0) !== crc16(head.subarray(2)) || payload < APP_DATA || AREA + payload + 64 > FLASH_SIZE) return { records, buf };
  sfc(buf, 0, payload + 64);
  for (let off = AREA + 32; off < AREA + APP_DATA; off += 32) {
    const r = buf.subarray(off, off + 32);
    if (r.readUInt16LE(0) !== crc16(r.subarray(2))) continue;
    const name = r.toString("latin1", 16, 28).split("\0")[0], address = r.readUInt32LE(4), size = r.readUInt32LE(8);
    if (name === "app.bin" || name === "cfg_tool.bin") {
      const at = AREA + address;
      if (at + size > FLASH_SIZE || r.readUInt16LE(2) !== crc16(buf.subarray(at, at + size))) continue;
    }
    records[name] = { address, size };
  }
  return { records, buf };
}

// what a flash holds: { model: "G" | "B" | null, kind: "factory" | "ours" | "other" | "broken", version, otp }
// The model is read from the firmware; where that is broken, from the settings M-VAVE's firmware left behind.
// other: a whole firmware that is neither M-VAVE's for a Tank v2 nor this one.
function identify(flash) {
  const { records, buf } = parse(flash), app = records["app.bin"];
  const otp = records.OTP ? { address: records.OTP.address, size: records.OTP.size } : null;
  if (app && records["cfg_tool.bin"]) {
    const text = buf.toString("latin1", AREA + app.address, AREA + app.address + app.size);
    const stock = /TANK-([GB])v2_(\d{3})\0/.exec(text), ours = /Tank-([GB]) (?:FX|Probe|Passthrough)\0/.exec(text);
    if (ours) return { model: ours[1], kind: "ours", version: null, otp };
    if (stock) return { model: stock[1], kind: "factory", version: stock[2], otp };
    return { model: null, kind: "other", version: null, otp };
  }
  const left = /TANK-([GB])v2_\d{3}\0/.exec(Buffer.from(flash).toString("latin1", 0x7B000, 0xBE000));
  return { model: left && left[1], kind: "broken", version: null, otp };
}

function cfgTool(flash) {
  const { records, buf } = parse(flash), r = records["cfg_tool.bin"];
  return r ? Buffer.from(buf.subarray(AREA + r.address, AREA + r.address + r.size)) : null;
}

// what installing `app` on a pedal whose flash is `before` writes -> { image, end }: [AREA, end) of image. The cabinets
// tankg_fx keeps at the end of the app area stay, if the new firmware does not reach them.
function installImage(app, before, spareTool) {
  const tool = cfgTool(before) || spareTool;
  if (!tool || sha256(tool) !== CFG_TOOL_SHA256) throw new Error("no valid cfg_tool.bin");
  const image = build(app, tool, before);
  if (image.subarray(APP_END).some((b) => b !== 0xFF)) throw new Error("the application does not fit");
  let end = APP_END;
  const cabinets = [];
  for (let a = IR_LO; a < APP_END; a += 0x4000) if (before.toString("latin1", a, a + 4) === "TGI1") cabinets.push(a);
  if (cabinets.length && image.subarray(IR_LO, APP_END).every((b) => b === 0xFF)) end = IR_LO;
  return { image, end, cabinets: end === IR_LO ? cabinets.length : 0 };
}

// whether `backup` can be this pedal's: the same boot head, and the same factory data in the OTP sector, which nothing
// writes. (A Tank-G's and a Tank-B's boot heads are the same, and the Tank-B's OTP is blank: the model is checked apart.)
function samePedal(before, backup) {
  if (!before.subarray(0, AREA).equals(backup.subarray(0, AREA))) return false;
  const { otp } = identify(backup);
  return !otp || before.subarray(otp.address, otp.address + otp.size).equals(backup.subarray(otp.address, otp.address + otp.size));
}

module.exports = { FLASH_SIZE, AREA, KEY_MAC, PAGE, SECTOR, BLOCK, APP_END, IR_LO, CHIP_KEY, CFG_TOOL_SHA256,
                   sha256, crc16, sfc, record, build, parse, identify, cfgTool, installImage, samePedal };
