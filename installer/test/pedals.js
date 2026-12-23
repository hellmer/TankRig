// SPDX-License-Identifier: MPL-2.0
// Flashes laid out as a Tank's, with made-up contents: no M-VAVE firmware in here.
"use strict";
const fs = require("node:fs"), path = require("node:path");
const J = require("../flash/jl.js");
const TOOL = fs.readFileSync(path.join(__dirname, "..", "assets", "cfg_tool.bin"));

function factory(model, otp = "", filler = "stock") {
  const img = Buffer.alloc(J.FLASH_SIZE, 0xFF);
  img.fill(0, 0, J.AREA);
  const app = Buffer.from(`${filler} `.repeat(4000) + `TANK-${model}v2_099\0`);
  app.copy(img, 0x4120);
  TOOL.copy(img, 0x4120 + app.length);
  J.record(img, 0x4020, "app.bin", J.crc16(app), 0x120, app.length, 0xFF82, 0);
  J.record(img, 0x4040, "cfg_tool.bin", J.crc16(TOOL), 0x120 + app.length, TOOL.length, 0xFF82, 0);
  J.record(img, 0x4060, "OTP", 0xFFFF, 0xBE000, 0x1000, 0x8192, 1);
  const payload = 0x120 + app.length + TOOL.length;
  J.record(img, 0x4000, "app_area_head", J.crc16(img.subarray(0x4020, 0x4000 + payload)), 0x02000120, payload, 0xFF83, 0);
  J.sfc(img, 0, payload + 64);
  img.write(`TANK-${model}v2_097\0`, 0xBBF0C, "latin1");       // the settings the factory firmware leaves
  img.write(otp, 0xBE000, "latin1");
  img.write("factory key", 0xFF000, "latin1");
  return img;
}
module.exports = { factory, TOOL };
