// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The desktop editor: a window with tools/editor/index.html. Electron, because the page talks to the pedal over Web
// MIDI, which the system web views of macOS and Linux do not have.
"use strict";
const { app, BrowserWindow, Menu, session } = require("electron");
const fs = require("fs"), path = require("path");

// packaged, the page is copied next to this file (package.json, build.files)
const PAGE = app.isPackaged ? path.join(__dirname, "editor", "index.html")
                            : path.join(__dirname, "..", "tools", "editor", "index.html");
const boundsFile = () => path.join(app.getPath("userData"), "window.json");
let win = null;

function readBounds() {
  try {
    const b = JSON.parse(fs.readFileSync(boundsFile(), "utf8"));
    if (b.width >= 600 && b.height >= 400) return { width: b.width, height: b.height };
  } catch { /* the first start */ }
  return { width: 1180, height: 860 };
}

function createWindow() {
  win = new BrowserWindow({
    ...readBounds(), minWidth: 600, minHeight: 400, backgroundColor: "#15171a", title: "Tank-G FX",
    webPreferences: { preload: path.join(__dirname, "preload.js"), backgroundThrottling: false },
  });
  // the page is local and has no links: nothing else opens in this window
  win.webContents.on("will-navigate", (e) => e.preventDefault());
  win.webContents.setWindowOpenHandler(() => ({ action: "deny" }));
  win.on("close", () => {
    try { fs.writeFileSync(boundsFile(), JSON.stringify(win.getNormalBounds())); } catch { /* only the size is lost */ }
  });
  win.on("closed", () => { win = null; });
  win.loadFile(PAGE);
}

function menu() {
  const view = { label: "Ver", submenu: [
    { role: "zoomIn", label: "Ampliar" }, { role: "zoomOut", label: "Reducir" }, { role: "resetZoom", label: "Tamaño normal" },
    { type: "separator" }, { role: "togglefullscreen", label: "Pantalla completa" },
    { role: "toggleDevTools", label: "Herramientas de desarrollo" } ] };
  const edit = { label: "Edición", submenu: [
    { role: "undo", label: "Deshacer" }, { role: "redo", label: "Rehacer" }, { type: "separator" },
    { role: "cut", label: "Cortar" }, { role: "copy", label: "Copiar" }, { role: "paste", label: "Pegar" },
    { role: "selectAll", label: "Seleccionar todo" } ] };
  return Menu.buildFromTemplate(process.platform === "darwin" ? [{ role: "appMenu" }, edit, view]
    : [{ label: "Archivo", submenu: [{ role: "quit", label: "Salir" }] }, edit, view]);
}

// one copy at a time: on Windows only one program can have the pedal's MIDI open
if (!app.requestSingleInstanceLock()) app.quit();
else {
  app.on("second-instance", () => { if (win) { if (win.isMinimized()) win.restore(); win.focus(); } });
  app.whenReady().then(() => {
    // MIDI is all the page needs; Electron asks for «midiSysex» even when the page wants no SysEx
    const allowed = (permission) => permission === "midi" || permission === "midiSysex";
    session.defaultSession.setPermissionRequestHandler((wc, permission, done) => done(allowed(permission)));
    session.defaultSession.setPermissionCheckHandler((wc, permission) => allowed(permission));
    session.defaultSession.setSpellCheckerLanguages([]);   // (or Chromium downloads a dictionary from Google)
    Menu.setApplicationMenu(menu());
    createWindow();
    app.on("activate", () => { if (!win) createWindow(); });
  });
  app.on("window-all-closed", () => { if (process.platform !== "darwin") app.quit(); });
}
