// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The window's side of helper.js: starts it, as an administrator where the system asks for one, and talks to it.
"use strict";
const net = require("node:net"), fs = require("node:fs"), os = require("node:os"), path = require("node:path");
const { spawn } = require("node:child_process"), { randomBytes } = require("node:crypto");
const { lines } = require("./helper.js"), { PedalError } = require("./loader.js");

const HELPER = path.join(__dirname, "helper.js");
const sh = (s) => "'" + s.replaceAll("'", "'\\''") + "'";
const ps = (s) => "'" + s.replaceAll("'", "''") + "'";

// how to start the helper on each system. macOS and Windows: their own dialog asks for the password or the permission.
function command(platform, exe, address, appArgs, helper = HELPER) {
  if (platform === "darwin") {
    const script = `ELECTRON_RUN_AS_NODE=1 ${sh(exe)} ${sh(helper)} ${sh(address)} >/dev/null 2>&1 &`;
    return ["/usr/bin/osascript", ["-e", `do shell script "${script.replace(/[\\"]/g, "\\$&")}" with administrator privileges`], {}];
  }
  if (platform === "win32") {                        // (an elevated process does not get our environment: main.js looks for this argument)
    const args = [...appArgs, "--flash-helper=" + address].map((a) => ps(`"${a}"`)).join(",");
    return ["powershell.exe", ["-NoProfile", "-NonInteractive", "-Command",
      `$ErrorActionPreference='Stop'; Start-Process -FilePath ${ps(exe)} -ArgumentList ${args} -Verb RunAs`], { windowsHide: true }];
  }
  return [exe, [helper, address], { env: { ...process.env, ELECTRON_RUN_AS_NODE: "1" } }];
}

class Helper {
  // appArgs: what comes before our arguments when the app is not packaged (electron <dir>). helper: the tests' own
  static async start({ platform = process.platform, exe = process.execPath, appArgs = [], helper, timeout = 180000 } = {}) {
    let dir = null, address;
    if (platform === "win32") address = "\\\\.\\pipe\\tank-fx-" + randomBytes(16).toString("hex");
    else {
      dir = fs.mkdtempSync(path.join(os.tmpdir(), "tank-fx-"));          // (only this user, and root, can get in)
      address = path.join(dir, "s");
    }
    const server = net.createServer();
    let timer, child;
    try {
      await new Promise((ok, fail) => server.once("error", fail).listen(address, ok));
      const socket = await new Promise((ok, fail) => {
        server.once("connection", ok);
        const [cmd, args, options] = command(platform, exe, address, appArgs, helper);
        child = spawn(cmd, args, { stdio: ["ignore", "ignore", "pipe"], ...options });
        let said = "";
        child.stderr.on("data", (d) => { said += d; });
        child.once("error", (e) => fail(new PedalError("helper", e.message)));
        child.once("exit", (code) => { if (code) fail(new PedalError(platform === "linux" ? "helper" : "denied", said.trim() || "exit code " + code)); });
        timer = setTimeout(() => fail(new PedalError("helper", "it did not start")), timeout);
      });
      return new Helper(socket);
    } finally {
      clearTimeout(timer);
      server.close();                                // no more connections; the one there is stays
      if (dir) fs.rmSync(dir, { recursive: true, force: true });
    }
  }

  constructor(socket) {
    this.socket = socket; this.waiting = new Map(); this.id = 0; this.closed = false;
    lines(socket, (m) => {
      const w = this.waiting.get(m.id);
      if (!w) return;
      if ("progress" in m) { w.progress(m.progress); return; }
      this.waiting.delete(m.id);
      if ("error" in m) w.fail(new PedalError(m.code, m.error)); else w.ok(m.ok);
    });
    socket.on("error", () => {});
    socket.on("close", () => {
      this.closed = true;
      for (const w of this.waiting.values()) w.fail(new PedalError("helper", "the helper stopped"));
      this.waiting.clear();
    });
  }

  request(op, args = {}, progress = () => {}) {
    if (this.closed) return Promise.reject(new PedalError("helper", "the helper stopped"));
    return new Promise((ok, fail) => {
      const id = ++this.id;
      this.waiting.set(id, { ok, fail, progress });
      this.socket.write(JSON.stringify({ id, op, ...args }) + "\n");
    });
  }

  open() { return this.request("open"); }
  async read(progress) { return Buffer.from(await this.request("read", {}, progress), "base64"); }
  program(image, end, progress) { return this.request("program", { image: image.toString("base64"), end }, progress); }
  restart() { return this.request("restart"); }
  close() { this.socket.end(); }
}

module.exports = { Helper, command };
