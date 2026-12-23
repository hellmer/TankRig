// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 David Hilowitz, tankg-fw contributors
// SCSI commands to the bootloader over USB itself (mass storage, bulk-only transport), with libusb: Linux and macOS. After
// tools/gx_macscsi.py. The system's disk driver holds the device: on Linux whoever may open it can take it back, on macOS
// only root can.
"use strict";
const usb = require("usb");
const { PedalError } = require("./loader.js");

const VID = 0x4C4A, TIMEOUT_MS = 10000;
const STALL = usb.usb.LIBUSB_TRANSFER_STALL;

const bulkOnly = (dev) => {
  try { return dev.configDescriptor.interfaces[0][0].bInterfaceClass === 8 && dev.configDescriptor.interfaces[0][0].bInterfaceProtocol === 0x50; }
  catch { return false; }
};
// JieLi's mass storage devices: enough to say «a pedal is in its bootloader», without opening it
const find = () => usb.getDeviceList().filter((d) => d.deviceDescriptor.idVendor === VID && bulkOnly(d));

class UsbDisk {
  constructor(dev) { this.dev = dev; this.tag = 0; }

  open() {
    try {
      this.dev.open();
      this.intf = this.dev.interface(0);
      if (this.intf.isKernelDriverActive()) this.intf.detachKernelDriver();
      this.intf.claim();
    } catch (e) {
      try { this.dev.close(); } catch { /* it never opened */ }
      if (e.errno === usb.usb.LIBUSB_ERROR_ACCESS) throw new PedalError("access", "no permission to open the bootloader");
      throw new PedalError(e.errno === usb.usb.LIBUSB_ERROR_BUSY ? "busy" : "usb", "opening the bootloader: " + e.message);
    }
    for (const e of this.intf.endpoints) { e.timeout = TIMEOUT_MS; this[e.direction] = e; }
  }

  async clear(ep, e) {
    if (e.errno !== STALL) throw new PedalError("usb", "USB transfer failed: " + e.message);
    await new Promise((done, fail) => ep.clearHalt((err) => err ? fail(new PedalError("usb", err.message)) : done()));
  }

  async status() {
    for (let i = 0; i < 2; i++) {                    // a stall before the status: clear it and read again
      try { return await this.in.transferAsync(13); } catch (e) { await this.clear(this.in, e); }
    }
    throw new PedalError("usb", "no command status");
  }

  async execute(cdb, { out, in: n = 0 }) {
    const length = out ? out.length : n, cbw = Buffer.alloc(31);
    this.tag = this.tag + 1 >>> 0;
    cbw.writeUInt32LE(0x43425355, 0);
    cbw.writeUInt32LE(this.tag, 4);
    cbw.writeUInt32LE(length, 8);
    cbw[12] = out ? 0 : 0x80;
    cbw[14] = cdb.length;
    cdb.copy(cbw, 15);
    let data = Buffer.alloc(0);
    try { await this.out.transferAsync(cbw); } catch (e) { throw new PedalError("usb", "USB transfer failed: " + e.message); }
    try {
      if (out) await this.out.transferAsync(Buffer.from(out));
      else if (n) data = await this.in.transferAsync(n);
    } catch (e) { await this.clear(out ? this.out : this.in, e); }
    const csw = await this.status();
    if (csw.length !== 13 || csw.readUInt32LE(0) !== 0x53425355 || csw.readUInt32LE(4) !== this.tag) throw new PedalError("usb", "bad command status");
    if (csw[12]) throw new PedalError("scsi", `command 0x${cdb.toString("hex", 0, 2)} failed (status ${csw[12]})`);
    return data;
  }

  async close() {
    await new Promise((done) => { try { this.intf.release(true, done); } catch { done(); } });
    try { this.dev.close(); } catch { /* gone already: the pedal restarted */ }
  }
}

module.exports = { find, open: (dev) => { const d = new UsbDisk(dev); d.open(); return d; } };
