# M-VAVE Tank-G v2: notes

## What has been checked (2026-12-20, on a unit with factory firmware 099)

| | |
|---|---|
| Chip | JieLi AC791N (WL82). Chip key `0x980F`, flash `0x856014` (Puya P25Q80H, 1 MiB): the same as the Galaxia and the FM-1 |
| USB, factory firmware | MIDI port `TANK-Gv2 MIDI 1` |
| Bootloader | The Galaxia's soft key (`F0 22 24 35 7D F7`, `tools/gx_softkey.py --port /dev/snd/midiCxD0`) restarts the Tank-G into the ROM's bootloader: USB `4c4a:8057`, which `lsusb` calls `WL80UBOOT1.00` |
| Backup | `tools/gx_flash.py backup` works unchanged and gives the same file, byte for byte, as the backup of UltraRig's installer |

## Map of the factory flash (`tools/jl_package.py check`)

| Zone | Address | Size | Note |
|---|---|---|---|
| Boot head | `0x00000` | `0x4000` | Never written |
| `app.bin` | `0x04120` | `0x75E7C` | M-VAVE's firmware |
| `cfg_tool.bin` | after `app.bin` | `0x17F` | Reused in every installation (it comes from the backup) |
| `VM` | `0x7B000` | `0x42000` | The factory firmware's data |
| `BTIF` | `0xBD000` | `0x1000` | |
| `OTP` | `0xBE000` | `0x1000` | **Data unique to the unit: never write it** |
| `USR` | `0xBF000` | `0x40000` | The factory firmware's data (presets, IRs...) |

It differs from the Galaxia, whose user zone starts at `0x7C000` and which has no `OTP`. What this means:

- `gx_flash.py install` writes only `0x4000..0x7BFFF` (up to `0x5BFFF` if it finds `tankg_fx` cabinets behind it,
  to keep them), so it does not touch `OTP`. It overwrites the first 4 KiB of `VM`, which only the factory firmware uses.
- `gx_flash.py restore` rewrites `0x4000..0xFEFFF` with your own backup, `OTP` included, with its same bytes.
- GalaxiaSDK's runtime keeps settings at `0xF0000..0xF1FFF` and prepares MIDI updates at
  `0xE0000..0xE4FFF`, inside `USR`. The probe turns both off (`GX_SETTINGS 0`, `GX_MIDI_UPDATE 0`) and writes
  nothing to the flash. `tankg_fx` does the same and keeps its presets in zones of its own, far from `OTP` ([below](#tankg_fxs-flash-presets-nam-captures-and-cabinets)).

## Controls, according to the factory firmware

Read in the factory `app.bin` 099 (decrypted with `jl_package.py`, disassembled with JieLi's `objdump`):

| What | Pins | Where the factory firmware does it |
|---|---|---|
| 15 knobs | Two 8:1 multiplexers with shared selection on `PC6`, `PC7` and `PC8` (bits 0, 1, 2). Positions 0–7 through ADC channel 3 (`PB1`), and 8–15 through channel 8 | The ADC interrupt of `adc_mux16`, `0x0200DD12` |
| 4 footswitches | `PH6`, `PH7`, `PA10` and `PH9` (bits 0–3 of its key map) | Key scan, `0x0200D72E` |

It fits the probe's first test (2026-12-20): with the selection floating, only one knob moved on channel 3,
and the footswitches gave no events because the probe did not watch port H.

## Map of the controls, checked with probe v2 (2026-12-20)

**Knobs**, from left to right and top to bottom, with their position on the multiplexers (all of them run over 0..~1020):

| Knob | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Position | 0 | 4 | 2 | 1 | 6 | 5 | 3 | 7 | 8 | 12 | 10 | 14 | 9 | 13 | 11 |

Positions 0–7 go through ADC channel 3 and 8–15 through channel 8. Position 15 has no knob.

**Footswitches** (pressed = 0):

| Footswitch | Pin | Note |
|---|---|---|
| A | `PA10` (ADC channel 2) | Without a pull-up it floats: at rest it reads ~420 on the ADC and comes back slowly on release. The factory firmware reads it as digital, so it needs a pull-up. The pin is deduced from the firmware; that channel 2 = `PA10` is still to be confirmed |
| B | `PH9` | Deduced from the order; still to be tried alone |
| C | `PH7` | `PH8` goes low too |
| D | `PH6` | `PH4` goes low too |

ADC channels 0, 12 and 13 float: they are not controls.

## Audio, according to the factory firmware

The audio link of factory firmware 099 (`0x02010F40..0x0201104A`) follows the Galaxia's sequence step by step:
ALNK0 on port A's group, `PA4` MCLK, `PA5` SCLK, `PA6` LRCK, `PA7` out to the converter and `PA8` in
from it, at 24 bits and 44,118 Hz (MCLK 11.2896 MHz). There is no converter reset (the Galaxia's `PA9`). Just before it
sets `PC0` and `PC10` to 0, and a second later its main loop sets `PC0` to 1. **`PC0` is the output's mute**
(checked on 20 Dec 2026: with `PC0` at 0 nothing sounds). Before the audio it also leaves `PA0..PA3` as outputs (with 29
pulses on `PA2`) and `PC1`, `PC5` at 1; what they do is not known yet. `boards/tankg` reproduces all of that and lifts the mute
0.5 s after starting the audio (`gx_mute_out()` puts it back).

Pin numbers in the factory firmware (useful for reading more of it): `PA0..15` = 0..15, `PB` = 16..31,
`PC` = 32..47; `gpio_direction_output(pin, value)` is at `0x02007FF0`.

## Preparing Linux (once)

The commands work in bash and in fish. `4c4a`: factory firmware and bootloader (JieLi); `1209`: our firmware.

```
sudo pacman -S --needed python-yaml python-crcmod alsa-utils picocom
printf '%s\n' 'SUBSYSTEMS=="usb", ATTRS{idVendor}=="4c4a", TAG+="uaccess"' \
    'SUBSYSTEMS=="usb", ATTRS{idVendor}=="1209", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/70-tankg.rules
sudo udevadm control --reload-rules; sudo udevadm trigger
sudo modprobe sg
```

`factory_backup.bin`, below, is the file `python3 tools/gx_flash.py backup factory_backup.bin` made from your own pedal.

## Phase 1a: the pin probe

`examples/tankg_probe` (board `boards/tankg_probe`) does not start the audio. The only output it drives is the
multiplexers' selection (`PC6`–`PC8`). It watches the inputs of ports A, B, C and H: it gives them a weak pull-up,
except on port H and `PA10`, which it leaves as they were, and reports when they change. It reads the ADC's 16 channels
and the multiplexers' 16 positions (`KNOB nn`).

### Installing it

```
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_probe
python3 tools/gx_softkey.py --port /dev/snd/midiC1D0           # the number from `amidi -l`
python3 tools/gx_flash.py install build/tankg_probe/tankg_probe.bin factory_backup.bin
```

The pedal comes back as `Tank-G Probe` (USB `1209:0007`), with MIDI, USB audio and a serial port.

### Using it

```
picocom /dev/ttyACM0
```

- Press each footswitch, one by one and slowly: a line `PIN PC05 1->0` comes out on pressing and `0->1` on release.
- Turn each knob from end to end: lines `KNOB 06 512` (the multiplexer's position) or `ADC 06 512` come out.
- Plug and unplug each jack.
- Commands (with Enter): `g` the ports' registers as the bootloader left them, `k` all the ADC's channels,
  `dig` / `ana` the ADC's pins as digital or analogue, `q` the periodic status line. `h` help.
- To leave picocom: Ctrl+A and then Ctrl+X.

Copy the whole output, with a note of what you touched at each moment, and above all `g`'s.

### Back to the factory firmware

```
python3 tools/gx_softkey.py                    # with the probe installed it finds it by itself (or 'u' in the console)
python3 tools/gx_flash.py restore factory_backup.bin
```

If something goes wrong: a firmware that fails to start twice in a row goes into the bootloader by itself, and
`restore` works from there. Last resort: the RP2040 dongle of
[FM-1 Transporter](https://github.com/kurogedelic/FM-1-transporter).

## Phase 1c: passthrough

`examples/tankg_passthrough` (board `boards/tankg`): the input goes to the output. Knob 1 (top left) =
volume (fully up, gain 1); footswitch A = mute. **Start with the amplifier or the headphones turned down.**

```
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_passthrough
python3 tools/gx_softkey.py
python3 tools/gx_flash.py install build/tankg_passthrough/tankg_passthrough.bin factory_backup.bin
picocom /dev/ttyACM0
```

The status line shows `peak_in` and `peak_out` (0..8388607): if `peak_in` rises when you play but nothing sounds, the
problem is in the output; if `peak_in` does not move, in the input.

**It sounds** (20 Dec 2026). The console also takes `o c0 1` (pin as an output, at 1 or 0), `i c0` (pin as an input) and
`s` (state of ports A, B, C and H), to try pins without installing again.


## Phase 2: effects (`examples/tankg_fx`)

Fourteen effect blocks, up to eight in the order you want, and the master volume after them. The reverb is that of GalaxiaSDK's
`examples/reverb` and the lo-fi is GalaxiaSDK's too; the rest is new (`fx_chain.c`, `fx_nam.c`, `fx_pitch.c`, `fx_m_*.c`). The chain and
the parameters are edited from the browser: see [EDITOR.md](EDITOR.md).

| Control | Function |
|---|---|
| Knob 1 | Master volume (fully up: gain 1) |
| Knobs 2–15 | Nothing, until the editor gives them a function |
| Footswitches A, B, C | Overdrive, delay and reverb on / off (when the delay goes off, its repeats die away by themselves); the editor can change them |
| Footswitch D | Mute, likewise |
| Everything else | From the editor |

The console's status line shows `load_avg_pm` and `load_peak_pm` (CPU load in thousandths): with NAM on,
keep an eye on the peak staying below 1000.

A knob takes over its parameter when you turn it; until then, what you set in the editor holds.

```
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx
python3 tools/gx_softkey.py
python3 tools/gx_flash.py install build/tankg_fx/tankg_fx.bin factory_backup.bin
```

Before installing, press “Disconnect” in the editor (or close it): while connected it holds the pedal's MIDI port
and `gx_softkey.py` cannot send the soft key (it says so and exits). `gx_flash.py` needs Linux's `sg` module
(`sudo modprobe sg`; to load it always: `echo sg | sudo tee /etc/modules-load.d/sg.conf`).

### Bluetooth

`tankg_fx` starts the radio before the audio and begins to advertise on the main loop's first turn
(`runtime/gx_ble.c`). Priorities: audio 3, Bluetooth 4, tick and USB 5. In the status line:

| Field | What it is |
|---|---|
| `ble` | 0 off, 1 advertising, 2 connected, 3 connected and the editor listening, 9 the radio did not start |
| `ble_start_us` | how long the radio took to start |
| `ble_cal` | the radio's calibration: 0 is good |
| `ble_uid` | 1: the address comes from the flash's unique number |
| `ble_mtu`, `ble_iv` | with a connection: packet size and interval (× 1.25 ms) |
| `ble_lost` | messages lost because they arrived with the ring full: must be 0 |
| `vdc14_boot`, `sysvdd_boot` | voltage levels when the firmware starts (on this pedal, 7 and 15, after cutting the power too) |
| `supply_ok` | 1: the voltages are as the factory sets them (7 and 15); if it is 0, the radio does not start |
| `isr_stack_free` | bytes of the interrupts' stack never used |
| `main_stack_free` | the same for the main loop's, out of 3840 (`tools/stack_use.py`: it uses 1136 at most) |

`b` + Enter turns Bluetooth off or on until the next start (to compare noise and load). If the radio fails when
starting, the pedal restarts and runs without Bluetooth until the power is cut or another version is installed.

**Power supply.** The first attempt on the pedal (22 Dec 2026) failed in the radio's calibration, with the program
counter corrupted. fm1-base documents the same failure on an FM-1, with the voltages the boot loader leaves there (VDC14
1.40 V, SYSVDD 1.26 V). `gx_supply` sets those of this pedal's factory firmware 099
(disassembled, `0x200ec7c`–`0x200ed66`): DC-DC on and the 1.3 V LDO off, `P3_ANA_CON6` level 7 (1.60 V), `P3_ANA_CON9`
level 15 (1.38 V), `ANA_CON7` 0xA5, `ANA_CON8` 0x96, `WLDO12_AUTO` 0xC0. With this
it starts, but the cause is not proven: this pedal already has 7 and 15 at the start, after 13 s without power too, so what
changes from the first attempt is the DC-DC and its settings, or the failure did not always happen.

**Measured** (22 Dec 2026, one unit, NAM on two cores; thousandths of load, average / peak): Bluetooth off 600 / 665, advertising
601 / 672, connected 602 / 720. No new late blocks in 10 minutes, 6 of 6 warm restarts with the radio running, 6 of 6 connections
from a PC (MTU 247, 30 ms), the whole state in 0.27 s, `ble_lost` 0, `isr_stack_free` 5656 at least. No clear difference in the digital
input noise. After cutting the power it starts too, and with an
external Bluetooth device connected: 612 / 698, no new late blocks. The noise at the analogue output is still to be measured.

## tankg_fx's flash: presets, NAM captures and cabinets

`examples/tankg_fx` writes in three zones:

- 0x5C000..0x7BFFF, the cabinets: it is the end of the application's zone, and `runtime/app.ld` stops the firmware
  from reaching it. `gx_flash.py install` keeps it if it finds cabinets; an earlier version of the script erases them.
- 0x81000..0x82FFF and 0x86000..0xB5FFF, the presets, the captures and the settings: the factory firmware leaves them
  blank and `gx_flash.py install` does not reach them. The OTP is at 0xBE000.

The code neither erases nor writes outside those ranges (`fx_store.c` and `main.c`'s function in RAM check it).
`gx_flash.py restore` with the factory backup leaves them as they were, and presets, captures and cabinets are lost with that.

| Zone | Contents |
|---|---|
| 0x5C000 + k·0x4000 (k 0..7) | cabinet k, in four sectors: a header page (`TGI1`, CRC-32 of bytes 8..35 and the samples; 8: how many samples; 12: the sum of their absolute values over 4096, rounded up; 16: gain as a float; 20: name) and up to 4096 samples of 24 bits at 44,118 Hz. The header is written last |
| 0x86000 + k·0x2000 (k 0..15) | capture k: a 32 B header (`TGN1`, CRC-32 of the weights, 48 kHz, input, output, name) and 1871 weights, in two sectors |
| 0xA6000 | log: 8 B entries, the last one says which preset to load at power-up |
| 0xA7000 + p·0x1000 (p 0..14) | preset p: 936 B in four pages (layout below) |
| 0x81000, 0x82000 | the footswitches' configuration: 64 B records (`TGC1`, sequence, CRC-32) in one sector; when it fills up, the other is erased and it goes on there. In bytes 40..55 of each record, the lights' settings (`lt_pack`), with the CRC-32 of 40..59 at 60: earlier firmware does not look at them, and its records (0xFF there) are the usual lights |

A preset, `TGPE`, 936 B:

| Bytes | Contents |
|---|---|
| up to 304 | `TGPE`, CRC-32, name, capture, the chain's 8 positions, the cabinet + 1 (0: none), 6 parameters of each of blocks 1..5 and 9..16 (in 9's, the parallel paths, erased in presets from before them; in 12's place, 22, and in 13's, 23), the footswitches' 12 actions, the 6 of blocks 17, 18 and 21 and, in the second page, the 6 of 20 and the equalizer's 12 (19). All of this is scene 1 |
| 304 | how many scenes (1..4) |
| from 308 | scenes 2, 3 and 4, 190 B each: the 95 16-bit values of `fx_scene.h`; those that do not exist, erased |
| from 878 | the thirteen parameters of the anti-resonance's fixed cuts and brightness (6..18) in scene 1; in the other scenes they go after everything else |
| from 904 | what each knob from 2 to 15 does (14 16-bit values: `block << 5 \| parameter`, 0 nothing) |
| from 932 | the two limits of the saturation's range in scene 1 |

Earlier formats are still read; what they lack comes in switched off or with no function. Older firmware does not read a newer format: it
sees the slot empty.

| Format | Size | Size of a scene | What it lacks |
|---|---|---|---|
| `TGP3` | 220 B | one scene | the blocks added later |
| `TGP4` | 244 B | one scene | the blocks added later |
| `TGP5` | 280 B | one scene | the blocks added later; it has the three-band equalizer |
| `TGP6` | 304 B | one scene | the blocks added later |
| `TGP7` | 686 B | 126 B | the compressor |
| `TGP8` | 722 B | 138 B | the Tube Screamer |
| `TGP9` | 752 B | 148 B | the fixed cuts |
| `TGPA` | 824 B | 166 B | one width for the four cuts, which goes to each, and no brightness |
| `TGPB` | 856 B | 174 B | the knobs' functions |
| `TGPC` | 884 B | 174 B | the saturation. Its cuts are at 830 and the knobs at 856 |
| `TGPD` | 920 B | 186 B | the saturation's range. Its cuts are at 866 and the knobs at 892 |

The last 256 B of each sector stay unwritten. Erases and writes go in steps of 200 µs right after
each audio block, suspending the flash in between (75h/7Ah); the console shows `st_steps` and `st_max_us` (the
longest step with interrupts off). A preset takes an instant; a capture, one or two seconds.
