// SPDX-License-Identifier: MPL-2.0
// Tells the page it runs in the desktop app: it connects to the pedal by itself.
"use strict";
require("electron").contextBridge.exposeInMainWorld("tankgDesktop", true);
