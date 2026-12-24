// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 TankRig contributors
// The packages, all of them from Linux:  node dist.js [linux] [win] [mac]      (after prepare.js; into dist/)
// macOS will not run an unsigned program on Apple silicon: away from a Mac, RCODESIGN=<path of rcodesign, from
// github.com/indygreg/apple-platform-rs> gives the app an ad-hoc signature. Nothing is signed with a developer's identity.
"use strict";
const fs = require("node:fs"), path = require("node:path");
const { execFileSync } = require("node:child_process");
const pkg = require("./package.json");
const sh = (cmd, ...args) => execFileSync(cmd, args, { cwd: __dirname, stdio: "inherit" });

async function mac() {
  const { packager } = await import("@electron/packager");
  const rcodesign = process.env.RCODESIGN;
  if (process.platform !== "darwin" && !rcodesign) throw new Error("set RCODESIGN (see the top of this file)");
  const dirs = await packager({
    dir: __dirname, out: path.join(__dirname, "dist"), overwrite: true, platform: "darwin", arch: ["arm64", "x64"],
    name: "TankRig Installer", appBundleId: pkg.build.appId, appCategoryType: "public.app-category.music", icon: "icon.icns",
    asar: { unpack: "**/*.node" }, electronVersion: require("electron/package.json").version,
    ignore: [/^\/(test|dist|prepare\.js|dist\.js|package-lock\.json)($|\/)/, /^\/node_modules\/(koffi|@koromix|@types)($|\/)/,
             /^\/node_modules\/usb\/(libusb|src|test)($|\/)/, /^\/node_modules\/usb\/prebuilds\/(?!darwin)[^/]+/],
  });
  for (const dir of dirs) {
    const app = path.join(dir, "TankRig Installer.app"), arch = dir.endsWith("arm64") ? "arm64" : "x64";
    if (rcodesign) sh(rcodesign, "sign", app); else sh("codesign", "--force", "--deep", "--sign", "-", app);
    const zip = path.join(__dirname, "dist", `TankRig-Installer-${pkg.version}-mac-${arch}.zip`);
    fs.rmSync(zip, { force: true });
    execFileSync("zip", ["-qry", zip, "TankRig Installer.app"], { cwd: dir, stdio: "inherit" });      // (-y: links stay links)
  }
}

(async () => {
  const want = process.argv.slice(2), all = !want.length;
  if (all || want.includes("linux")) sh("npx", "electron-builder", "--linux", "--publish", "never");
  if (all || want.includes("win")) {
    // koffi's part for Windows, which npm leaves out on another system
    const koffi = JSON.parse(fs.readFileSync(path.join(__dirname, "node_modules", "koffi", "package.json"), "utf8")).version;
    if (!fs.existsSync(path.join(__dirname, "node_modules", "@koromix", "koffi-win32-x64"))) {
      sh("npm", "install", "--no-save", "--force", "--os=win32", "--cpu=x64", "@koromix/koffi-win32-x64@" + koffi);
    }
    sh("npx", "electron-builder", "--win", "--x64", "--publish", "never");
  }
  if (all || want.includes("mac")) await mac();
})().catch((e) => { console.error(e); process.exit(1); });
