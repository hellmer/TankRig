// SPDX-License-Identifier: MPL-2.0
// Tells the page it runs in the desktop app: it connects to the pedal by itself, and the menu follows its language.
"use strict";
const { contextBridge, ipcRenderer } = require("electron");
contextBridge.exposeInMainWorld("tankgDesktop", { setLang: (lang) => ipcRenderer.send("lang", String(lang)) });
