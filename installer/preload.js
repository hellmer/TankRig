// SPDX-License-Identifier: MPL-2.0
"use strict";
const { contextBridge, ipcRenderer } = require("electron");
const api = {};
for (const name of ["info", "bootloader", "job", "answer", "allowLinux", "backups", "addBackup", "showFolder", "link"]) api[name] = (arg) => ipcRenderer.invoke(name, arg);
for (const name of ["step", "ask", "stay"]) api["on" + name] = (f) => ipcRenderer.on(name, (e, m) => f(m));
contextBridge.exposeInMainWorld("installer", api);
