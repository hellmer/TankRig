// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 TankRig contributors
// The firmware installer: a window that walks the person through putting tankg_fx on a Tank-G v2 or a Tank-B v2, or the
// factory firmware back. The page finds the pedal over Web MIDI and sends it to its bootloader; here are the files, the
// helper process that talks to the bootloader (flash/helper.js), and the order things happen in (flash/job.js).
"use strict";
const { app, BrowserWindow, Menu, dialog, ipcMain, session, shell } = require("electron");
const fs = require("node:fs"), path = require("node:path");
const { execFile } = require("node:child_process");

const helperArg = process.argv.find((a) => a.startsWith("--flash-helper="));
if (helperArg) {                                     // Windows starts the helper as this same program, as administrator
  require("./flash/helper.js").serve(helperArg.slice(helperArg.indexOf("=") + 1)).finally(() => process.exit(0));
} else start();

function start() {
  const { Helper } = require("./flash/client.js"), { transport } = require("./flash/helper.js");
  const { Backups } = require("./flash/backups.js"), { run } = require("./flash/job.js"), { sha256 } = require("./flash/jl.js");
  const { FLASH_SIZE } = require("./flash/jl.js");
  const TEST = app.isPackaged ? null : process.env.TANKFX_TEST;          // test/app.test.js: a simulated bootloader
  const LINKS = { editor: "https://drop-e5217aa8-22b.butternut-topaz.workers.dev/" };
  const ASSETS = path.join(__dirname, "assets");
  const manifest = JSON.parse(fs.readFileSync(path.join(ASSETS, "manifest.json"), "utf8"));
  let win = null, helper = null, busy = false, answer = null, backups;

  const firmware = (model) => {
    const f = manifest.firmware[model], data = fs.readFileSync(path.join(ASSETS, f.file));
    if (sha256(data) !== f.sha256) throw Object.assign(new Error(f.file + " is damaged"), { code: "internal" });
    return data;
  };
  const tell = (step, fraction) => { if (win) win.webContents.send("step", { step, fraction }); };
  const ask = (question, details) => new Promise((ok) => { answer = ok; if (win) win.webContents.send("ask", { question, details }); else ok(null); });

  async function job({ task, backup, expect }) {
    if (busy) throw Object.assign(new Error("already working"), { code: "internal" });
    busy = true;
    try {
      tell("helper", 0);
      if (!helper || helper.closed) {
        helper = await Helper.start({ appArgs: app.isPackaged ? [] : [app.getAppPath()], helper: TEST ? path.join(TEST, "fake-helper.js") : undefined });
      }
      return await run({ helper, backups, firmware, spareTool: fs.readFileSync(path.join(ASSETS, "cfg_tool.bin")), task, backup, expect, tell, ask });
    } finally { busy = false; answer = null; }
  }

  // Linux: let whoever sits at the computer open the pedal, its bootloader included. The system asks for the password.
  const RULES = ["4c4a", "3654", "1209"].map((v) => `SUBSYSTEMS=="usb", ATTRS{idVendor}=="${v}", TAG+="uaccess"`);
  const RULE_FILE = "/etc/udev/rules.d/70-tankrig.rules";
  const allowScript = `printf '%s\\n' ${RULES.map((r) => `'${r}'`).join(" ")} > ${RULE_FILE} && udevadm control --reload-rules && ` +
                      "udevadm trigger --subsystem-match=usb --subsystem-match=sound && udevadm settle --timeout=10";
  const allowLinux = () => new Promise((ok) => {
    execFile("pkexec", ["/bin/sh", "-c", allowScript], (e) => ok(e ? { ok: false, command: `sudo sh -c "${allowScript.replace(/[\\"$`]/g, "\\$&")}"` } : { ok: true }));
  });

  const listed = () => backups.list().map(({ name, date, sha256: id, model, kind, version }) => ({ name, date, id, model, kind, version }));
  const handlers = {
    info: () => ({ platform: process.platform, version: manifest.version, commit: manifest.commit, folder: backups.dir, backups: listed() }),
    bootloader: () => { try { return (TEST ? require(path.join(TEST, "fake-disk.js")) : transport()).find().length; } catch { return 0; } },
    job: (m) => job(m).then((ok) => ({ ok }), (e) => ({ error: e.message, code: e.code || "internal" })),
    answer: (value) => { const a = answer; answer = null; if (a) a(value); },
    allowLinux,
    backups: listed,
    async addBackup() {
      const { filePaths } = await dialog.showOpenDialog(win, { properties: ["openFile"], filters: [{ name: "Flash (.bin)", extensions: ["bin"] }] });
      if (!filePaths.length) return { cancelled: true };
      try {
        if (fs.statSync(filePaths[0]).size !== FLASH_SIZE) return { ok: false };
        const b = backups.save(fs.readFileSync(filePaths[0]));
        return b ? { ok: true, id: b.sha256 } : { ok: false };
      } catch (e) { return { ok: false, error: e.message }; }
    },
    showFolder: () => { fs.mkdirSync(backups.dir, { recursive: true }); return shell.openPath(backups.dir); },
    link: (which) => { if (Object.hasOwn(LINKS, which)) return shell.openExternal(LINKS[which]); },
  };

  function createWindow() {
    win = new BrowserWindow({
      width: 860, height: 640, useContentSize: true, minWidth: 640, minHeight: 520, backgroundColor: "#121416", title: "TankRig",
      webPreferences: { preload: path.join(__dirname, "preload.js"), backgroundThrottling: false },
    });
    win.webContents.on("will-navigate", (e) => e.preventDefault());
    win.webContents.setWindowOpenHandler(() => ({ action: "deny" }));
    win.on("close", (e) => { if (busy) { e.preventDefault(); win.webContents.send("stay"); } });
    win.on("closed", () => { win = null; });
    win.loadFile(path.join(__dirname, "page", "index.html"));
  }

  if (!app.requestSingleInstanceLock()) { app.quit(); return; }
  app.on("second-instance", () => { if (win) { if (win.isMinimized()) win.restore(); win.focus(); } });
  app.whenReady().then(() => {
    backups = TEST ? new Backups(path.join(app.getPath("userData"), "backups"))
                   : new Backups(path.join(app.getPath("documents"), "TankRig"), path.join(app.getPath("documents"), "Tank FX"));   // (its name until 0.1.0)
    const allowed = (permission) => permission === "midi" || permission === "midiSysex";
    session.defaultSession.setPermissionRequestHandler((wc, permission, done) => done(allowed(permission)));
    session.defaultSession.setPermissionCheckHandler((wc, permission) => allowed(permission));
    session.defaultSession.setSpellCheckerLanguages([]);   // (or Chromium downloads a dictionary from Google)
    Menu.setApplicationMenu(process.platform === "darwin" ? Menu.buildFromTemplate([{ role: "appMenu" }, { role: "editMenu" }]) : null);
    for (const [name, f] of Object.entries(handlers)) ipcMain.handle(name, (e, arg) => f(arg));
    createWindow();
  });
  app.on("window-all-closed", () => { if (helper) helper.close(); app.quit(); });
}
