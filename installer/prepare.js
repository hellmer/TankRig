// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// Put what the installer carries in assets/: the firmware of both pedals, jl-uboot-tool's loader and the SDK's cfg_tool.bin.
//   BACKUP=<a gx_flash.py backup> node prepare.js     (or build/sdk/cfg_tool.bin, from tools/gx_pkg.py sdk-files)
// First: JIELI_TOOLCHAIN=... ./build.sh tankg_fx, and the same with BOARD=tankb.
"use strict";
const fs = require("node:fs"), path = require("node:path");
const { execFileSync } = require("node:child_process");
const { sha256, cfgTool, identify, installImage, FLASH_SIZE, CFG_TOOL_SHA256 } = require("./flash/jl.js");

const ROOT = path.join(__dirname, ".."), OUT = path.join(__dirname, "assets");
const git = (...a) => execFileSync("git", ["-C", ROOT, ...a], { encoding: "utf8" }).trim();
const SDK = path.join(ROOT, "build", "sdk", "cfg_tool.bin");
const tool = process.env.BACKUP ? cfgTool(fs.readFileSync(process.env.BACKUP)) : fs.readFileSync(SDK);
if (!tool || sha256(tool) !== CFG_TOOL_SHA256) throw new Error("cfg_tool.bin is not the AC79 SDK's");

fs.rmSync(OUT, { recursive: true, force: true });
fs.mkdirSync(OUT);
const firmware = {};
for (const [model, name] of [["G", "tankg_fx"], ["B", "tankg_fx-tankb"]]) {
  const app = fs.readFileSync(path.join(ROOT, "build", name, name + ".bin")), file = `tank${model.toLowerCase()}_fx.bin`;
  const is = identify(installImage(app, Buffer.alloc(FLASH_SIZE, 0xFF), tool).image);
  if (is.model !== model || is.kind !== "ours") throw new Error(`${name}.bin is not the Tank-${model}'s firmware`);
  fs.writeFileSync(path.join(OUT, file), app);
  firmware[model] = { file, sha256: sha256(app) };
}
fs.writeFileSync(path.join(OUT, "cfg_tool.bin"), tool);
fs.copyFileSync(path.join(ROOT, "tools", "jl-uboot-tool", "data", "loaderblobs", "usb", "wl82loader.bin"), path.join(OUT, "wl82loader.bin"));
fs.copyFileSync(path.join(ROOT, "bsp", "LICENSES", "Apache-2.0.txt"), path.join(OUT, "Apache-2.0.txt"));
for (const f of ["LICENSE", "NOTICE"]) fs.copyFileSync(path.join(ROOT, f), path.join(OUT, f));
const dirty = git("status", "--porcelain", "--", "examples", "runtime", "boards", "bt", "loader") ? "+" : "";
// the firmware's version is the last change to its sources
const [commit, date] = git("log", "-1", "--format=%h %cs", "--", "examples/tankg_fx", "runtime", "boards", "bt").split(" ");
fs.writeFileSync(path.join(OUT, "manifest.json"), JSON.stringify({ version: date, commit: commit + dirty, firmware }, null, 2) + "\n");
console.log(`assets: firmware of ${date} (${commit}${dirty}) for the Tank-G and the Tank-B`);
