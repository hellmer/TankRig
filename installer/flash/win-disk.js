// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// SCSI commands to the bootloader through Windows' disk driver (IOCTL_SCSI_PASS_THROUGH_DIRECT), which needs an
// administrator. Finding it does not: the descriptor of every disk can be asked for without opening the disk itself.
"use strict";
const koffi = require("koffi");
const { PedalError } = require("./loader.js");

const k32 = koffi.load("kernel32.dll");
const CreateFile = k32.func("intptr_t __stdcall CreateFileW(str16 name, uint32_t access, uint32_t share, void *security, uint32_t how, uint32_t flags, intptr_t template)");
const CloseHandle = k32.func("int __stdcall CloseHandle(intptr_t handle)");
const DeviceIoControl = k32.func("int __stdcall DeviceIoControl(intptr_t handle, uint32_t code, void *in, uint32_t inSize, void *out, uint32_t outSize, _Out_ uint32_t *returned, void *overlapped)");
const GetLastError = k32.func("uint32_t __stdcall GetLastError()");

const RW = 0xC0000000, SHARE = 3, OPEN_EXISTING = 3;
const PASS_THROUGH = 0x4D014, QUERY_PROPERTY = 0x2D1400, BUS_USB = 7, ACCESS_DENIED = 5;
const SPTD = 56, SENSE = 32;                         // sizeof(SCSI_PASS_THROUGH_DIRECT) on 64-bit Windows
if (koffi.sizeof("void *") !== 8) throw new Error("64-bit Windows only");

const PATHS = [...Array.from({ length: 32 }, (_, i) => `\\\\.\\PhysicalDrive${i}`), ...Array.from({ length: 8 }, (_, i) => `\\\\.\\CdRom${i}`)];

// { vendor, product } of a USB disk, or null
function describe(path) {
  const h = CreateFile(path, 0, SHARE, null, OPEN_EXISTING, 0, 0);
  if (Number(h) === -1) return null;
  try {
    const out = Buffer.alloc(1024), got = [0];
    if (!DeviceIoControl(h, QUERY_PROPERTY, Buffer.alloc(12), 12, out, out.length, got, null) || out.readUInt32LE(28) !== BUS_USB) return null;
    const text = (at) => { const o = out.readUInt32LE(at); return o && o < out.length ? out.toString("latin1", o, out.indexOf(0, o)).trim() : ""; };
    return { vendor: text(12), product: text(16) };
  } finally { CloseHandle(h); }
}

const find = () => PATHS.filter((p) => { const d = describe(p); return d && d.vendor.toUpperCase() === "WL82" && d.product.toUpperCase().startsWith("UBOOT1.00"); });

class WinDisk {
  constructor(path) {
    this.h = CreateFile(path, RW, SHARE, null, OPEN_EXISTING, 0, 0);
    if (Number(this.h) === -1) {
      const e = GetLastError();
      throw new PedalError(e === ACCESS_DENIED ? "access" : "usb", `opening ${path}: error ${e}`);
    }
  }

  async execute(cdb, { out, in: n = 0 }) {
    const data = out ? Buffer.from(out) : Buffer.alloc(n), p = Buffer.alloc(SPTD + SENSE), got = [0];
    p.writeUInt16LE(SPTD, 0);
    p[6] = cdb.length;
    p[7] = SENSE;
    p[8] = out ? 0 : n ? 1 : 2;                      // to the device, from it, or no data
    p.writeUInt32LE(data.length, 12);
    p.writeUInt32LE(10, 16);                         // seconds
    if (data.length) p.writeBigUInt64LE(BigInt(koffi.address(data)), 24);
    p.writeUInt32LE(SPTD, 32);
    cdb.copy(p, 36);
    if (!DeviceIoControl(this.h, PASS_THROUGH, p, p.length, p, p.length, got, null)) throw new PedalError("usb", "SCSI pass-through: error " + GetLastError());
    if (p[2]) throw new PedalError("scsi", `command 0x${cdb.toString("hex", 0, 2)} failed (status ${p[2]})`);
    return out ? Buffer.alloc(0) : data.subarray(0, p.readUInt32LE(12));
  }

  async close() { CloseHandle(this.h); }
}

module.exports = { find, open: (path) => new WinDisk(path) };
