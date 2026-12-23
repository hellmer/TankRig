// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The packaged app starts its real helper, which looks for a pedal and finds none.  Without a pedal in its bootloader.
//   node test/packaged.test.js dist/linux-unpacked/tank-fx-installer
"use strict";
const assert = require("node:assert/strict"), path = require("node:path");
const { _electron } = require("playwright-core");
(async () => {
  const root = process.getuid && process.getuid() === 0;
  const app = await _electron.launch({ executablePath: path.resolve(process.argv[2]), args: root ? ["--no-sandbox", "--disable-gpu"] : [] });
  try {
    const page = await app.firstWindow();
    await page.waitForSelector("h2");
    assert.equal(await page.evaluate(() => installer.bootloader()), 0, "a pedal is in its bootloader: not run");
    assert.equal((await page.evaluate(() => installer.job({ task: "install" }))).code, "none");
    console.log("packaged.test: ok");
  } finally { await app.close(); }
})().catch((e) => { console.error(e); process.exit(1); });
