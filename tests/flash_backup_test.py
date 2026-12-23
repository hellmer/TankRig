#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 tankg-fw contributors
"""tools/gx_flash.py against a simulated pedal (no hardware): the backup of one Tank is not written to another, though
their boot heads are the same.
  python3 tests/flash_backup_test.py"""
import contextlib, io, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import gx_flash as F  # noqa: E402
import jl_package as J  # noqa: E402


def dump(otp):
    """A flash laid out as a Tank's, with `otp` at the start of its OTP sector."""
    img = bytearray(b"\xff" * F.FLASH_SIZE)
    img[:0x4000] = bytes(0x4000)
    app, tool = b"stock" * 100, b"tool" * 10
    img[0x4120:0x4120 + len(app) + len(tool)] = app + tool
    J.record(img, 0x4020, "app.bin", J.crc16(app), 0x120, len(app), 0xFF82, 0)
    J.record(img, 0x4040, "cfg_tool.bin", J.crc16(tool), 0x120 + len(app), len(tool), 0xFF82, 0)
    if otp is not None:
        J.record(img, 0x4060, "OTP", 0xFFFF, 0xBE000, 0x1000, 0x8192, 1)
    payload = 0x120 + len(app) + len(tool)
    J.record(img, 0x4000, "app_area_head", J.crc16(img[0x4020:0x4000 + payload]), J.ENTRY, payload, 0xFF83, 0)
    J.sfc(img, 0, payload + 64)
    if otp:
        img[0xBE000:0xBE000 + len(otp)] = otp
    return bytes(img)


class Pedal:
    flash, wrote = b"", False
    def check(self): pass
    def restart(self): pass
    def read_twice(self): return Pedal.flash
    def program(self, image, end): Pedal.wrote = True


def run(pedal, backup, *args):
    Pedal.flash, Pedal.wrote = pedal, False
    with tempfile.TemporaryDirectory() as d:
        app, b = Path(d) / "app", Path(d) / "backup"
        app.write_bytes(b"app!" * 10)
        b.write_bytes(backup)
        sys.argv = ["gx_flash.py"] + [{"APP": str(app), "BACKUP": str(b)}.get(a, a) for a in args]
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                F.main()
        except SystemExit as e:
            assert "another pedal" in str(e), e
            assert not Pedal.wrote
    return Pedal.wrote


F.Pedal, F.need_modules = Pedal, lambda: None
g, b, galaxia = dump(b"0123456789"), dump(b""), dump(None)
for cmd in (("install", "APP", "BACKUP"), ("restore", "BACKUP")):
    assert run(g, g, *cmd) and run(b, b, *cmd)              # its own backup
    assert not run(b, g, *cmd) and not run(g, b, *cmd)      # the other pedal's
    assert run(galaxia, galaxia, *cmd)
ours = bytearray(b)
ours[0x4000:0x7C000] = bytes(0x78000)                       # (with our firmware in it, still its own)
assert run(bytes(ours), b, "restore", "BACKUP")
assert run(b, g, "restore", "--other-otp", "BACKUP")
print("flash_backup_test: ok")
