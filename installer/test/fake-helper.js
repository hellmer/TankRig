// SPDX-License-Identifier: MPL-2.0
"use strict";
require("../flash/helper.js").serve(process.argv[2], () => require("./fake-disk.js")).then(() => process.exit(0));
