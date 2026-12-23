// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The part that touches the pedal's bootloader, in a process of its own because Windows and macOS only let an
// administrator do it. It reads and writes no files and decides nothing: the window's process asks over a socket, one
// JSON line per message, and Pedal keeps every write out of the boot head and the key area.
//   { id, op: "open" | "read" | "program" | "restart", ... } -> { id, progress }*, then { id, ok } or { id, error, code }
"use strict";
const net = require("node:net"), fs = require("node:fs"), path = require("node:path");
const { Pedal, PedalError } = require("./loader.js");

const LOADER = path.join(__dirname, "..", "assets", "wl82loader.bin");       // (prepare.js puts it there)
const transport = () => require(process.platform === "win32" ? "./win-disk.js" : "./usb-disk.js");

function lines(socket, take) {
  let rest = "";
  socket.setEncoding("utf8");
  socket.on("data", (d) => {
    const parts = (rest + d).split("\n");
    rest = parts.pop();
    for (const p of parts) if (p) take(JSON.parse(p));
  });
}

// load: () => the transport, a module with find() and open(found)
function serve(address, load = transport) {
  return new Promise((done) => {
    const socket = net.connect(address), say = (m) => socket.write(JSON.stringify(m) + "\n");
    let disk = null, pedal = null, queue = Promise.resolve();
    const close = async () => { const d = disk; disk = pedal = null; if (d) await d.close(); };
    const ops = {
      async open() {
        await close();
        const t = load(), found = t.find();
        if (found.length !== 1) throw new PedalError(found.length ? "several" : "none", found.length + " pedals in the bootloader");
        disk = t.open(found[0]);
        const p = new Pedal(disk);
        try { await p.start(fs.readFileSync(LOADER)); } catch (e) { await close(); throw e; }
        pedal = p;
      },
      async read(m, progress) { return (await pedal.readTwice(progress)).toString("base64"); },
      async program(m, progress) { await pedal.program(Buffer.from(m.image, "base64"), m.end, progress); },
      async restart() { await pedal.restart(); await close(); },
    };
    lines(socket, (m) => {
      queue = queue.then(async () => {
        let last = 0;
        const progress = (f) => { if (f - last >= 0.005 || f >= 1) { last = f; say({ id: m.id, progress: f }); } };
        try {
          if (!Object.hasOwn(ops, m.op)) throw new PedalError("internal", "unknown request");
          if (m.op !== "open" && !pedal) throw new PedalError("none", "the bootloader is not open");
          say({ id: m.id, ok: await ops[m.op](m, progress) ?? true });
        } catch (e) { say({ id: m.id, error: e.message, code: e.code || "internal" }); }
      });
    });
    socket.on("error", () => {});
    socket.on("close", () => queue.then(close).then(done, done));      // (a write under way is finished first)
  });
}

module.exports = { serve, lines, transport };
if (require.main === module) serve(process.argv[2]).then(() => process.exit(0));
