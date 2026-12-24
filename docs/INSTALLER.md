# The firmware installer

An application apart from the editor (`installer/`, Electron) that puts `tankg_fx` on a **Tank-G v2** or a **Tank-B v2** without a terminal,
on Linux, Windows and macOS. In English and Spanish. It recognises the pedal, saves a backup of its flash, installs and verifies; it also
updates, and goes back to the factory firmware. It carries both firmwares inside.

## What it does, in order

1. Finds the pedal by the name of its MIDI port (`TANK-Gv2`, `TANK-Bv2`, `Tank-G FX`, `Tank-B FX`) and sends it the soft key. With UltraRig
   it explains and stops: UltraRig does not obey the soft key.
2. Reads the whole flash twice and compares the reads.
3. Checks which pedal it is **in the flash itself**, not only by name: if they do not match, or the firmware is not a Tank v2's, it writes
   nothing.
4. Saves the backup in the `TankRig` folder of your Documents (it also finds those in `Tank FX`, its name in earlier versions). If the pedal
   already ran `tankg_fx` and there is no factory backup of it, it warns and asks.
5. Writes only `0x4000`–`0x7BFFF` (up to `0x5BFFF` if there are cabinets stored, to keep them), reads it back and compares it. If the pedal
   already had that version, it does not write.
6. Restarts it and waits for it to come back.

Going back to factory writes `0x4000`–`0xFEFFF`, only with a backup of the same model, with the same boot head and the same `OTP` zone. **The
Tank-B's `OTP` comes blank, so it cannot tell two Tank-Bs apart.** The boot head and the key area are never written.

If it does not get as far as writing, it restarts the pedal with what it had. If it fails halfway, it offers to write again with the pedal
still plugged in. If the power goes halfway, we do not know whether the chip goes back to the bootloader by itself: untried.

The image it writes is the same, byte for byte, as `tools/gx_flash.py install`'s.

## On each system

| | How it talks to the bootloader | Permission | Status |
|---|---|---|---|
| Linux | USB directly (libusb) | A udev rule, once; the installer adds it (it asks for the password) | Tried on a Tank-G and a Tank-B |
| Windows (x64) | the disk driver (`SCSI_PASS_THROUGH_DIRECT`) | Administrator on every installation | **Never run** |
| macOS (Apple silicon and Intel) | USB directly (libusb) | Password on every installation | **Never run** |

**Tried on both pedals** (23 Dec 2026, from Linux, with `tankg_fx` already on them): the Tank-G from the source and the Tank-B with the
AppImage, 11 to 14 s each time; presets, captures and settings identical byte for byte. Still to be tried on a real pedal: installing from
the factory firmware, going back to it, and the permission step on a Linux that lacks it.

The packages carry no developer signature. On Windows, SmartScreen: “More info”, “Run anyway”. On macOS: System Settings, Privacy &
Security, “Open Anyway”.

The part that writes to the pedal (`flash/helper.js`) runs in a process of its own, the only one with administrator rights. It opens no
files: it gets the image from the window and refuses any address outside the allowed zone.

## Making the packages

All of them from Linux, with Node 22. They carry nothing of M-VAVE's: `cfg_tool.bin` is from JieLi's SDK (Apache-2.0) and is taken from a
factory backup (or from `build/sdk`, see `tools/gx_pkg.py sdk-files`), checking its SHA-256.

```
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx
BOARD=tankb JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx
cd installer
npm ci
BACKUP=factory_backup.bin node prepare.js          # gathers the firmwares in assets/
npm test                                           # with a simulated pedal
node dist.js linux win                             # -> dist/
node test/packaged.test.js dist/linux-unpacked/tankrig-installer      # the package starts its helper (no pedal in the bootloader)
RCODESIGN=/path/to/rcodesign node dist.js mac      # the ad-hoc signature Apple silicon asks for
```

**Every new version of the firmware needs the installer made again**, because it carries it inside.
