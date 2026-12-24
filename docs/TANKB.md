# M-VAVE Tank-B v2: notes

`tankg_fx` starts and runs on a Tank-B v2 (23 Dec 2026). What follows comes from comparing the factory backups of a Tank-B v2 (firmware 100)
and a Tank-G v2 (099), reading their code (2026-12-23). The Tank-B v1 has different audio hardware, according to UltraRig's author: this is
not for it.

## What is the same as on the Tank-G v2

The same pins and constants as in [TANKG.md](TANKG.md) for the 15 knobs (multiplexers on `PC6`–`PC8`, ADC channels 3 and 8), the
four footswitches, the audio (`PA4`–`PA8`), the mute (`PC0`), the display, the knob LEDs, the rings (`PC10`) and the power supply.
Also the chip key (`0x980F`), the flash (`0x856014`) and the boot head (`0x0000`–`0x3FFF`), byte for byte. That is why
`boards/tankb` is the Tank-G's board under another name.

| Routine in the factory firmware | Tank-B 100 | Tank-G 099 |
|---|---|---|
| Multiplexer and ADC | `0x200E52A` | `0x200DD12` |
| Footswitches | `0x200DF46` | `0x200D72E` |
| Audio | `0x201175C` | `0x2010F40` |
| Power supply | `0x200F47C` | `0x200EC7C` |

## What changes

- The panel's printing, what each knob does in the factory firmware and the rings' factory colours (A green, B purple, C red, D blue).
  `tankg_fx` gives the rings the colour of what each footswitch does, so it is not affected.
- The factory `app.bin` ends at `0x7E4BB` and `VM` starts at `0x7F000`. `OTP` is at `0xBE000` too, but blank.
- There is factory data at `0x87000`–`0x8916A`, where `tankg_fx` keeps NAM captures 1 and 2: saving one there erases it. It comes back
  when the factory backup is restored.

To be checked on the pedal: the order of knobs and footswitches on the panel, the colour of each knob LED, and the input and output level.

Checked on a pedal (2026-12-23): from the factory it is USB `3654:7756`, `TANK-Bv2`; the soft key takes it to the bootloader and `gx_flash.py
backup` works. With UltraRig on it (`3654:5155`) the soft key does nothing: go back to factory with UltraRig's installer first.
The udev rule in [TANKG.md](TANKG.md) also needs the vendor `3654`:

```
echo 'SUBSYSTEMS=="usb", ATTRS{idVendor}=="3654", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/70-tankb.rules
sudo udevadm control --reload-rules
```

## Installing

With **its own factory backup**, not the Tank-G's. `gx_flash.py` refuses if the pedal's `OTP` zone is not the backup's, but it
cannot tell apart two pedals that have it blank. Leave only the Tank-B connected.

```
python3 tools/gx_softkey.py                                # from the factory firmware
python3 tools/gx_flash.py backup tankb_factory.bin
BOARD=tankb JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx
python3 tools/gx_softkey.py                                # (the backup restarted the pedal)
python3 tools/gx_flash.py install build/tankg_fx-tankb/tankg_fx-tankb.bin tankb_factory.bin
```

Back to factory: `python3 tools/gx_softkey.py` and `python3 tools/gx_flash.py restore tankb_factory.bin`.
