# Changelog

## Unreleased

- **The project is called TankRig** (it was tankg-fw), and so are the editor, the desktop application and the installer. The firmware's names over USB
  and Bluetooth do not change, nor do presets and their files. The installer saves backups in `TankRig`, in your Documents, and still finds those in `Tank FX`.
- **The editor is on the web**, <https://hellmer.github.io/TankRig/> (`tools/publish_editor.sh`), and the documentation is in English.
- **The editor has a new look, made with [TOTEMui](https://totem.iltim.as)** (tried against the firmware's own code on a computer, not yet with a pedal): its
  knobs, faders, switches and meters, its pixel font and its colours; the blocks keep theirs, those of the pedal's rings. Everything is where it was and does what
  it did. The level in and out of a block is now two meters. The page is still one file that needs no network; its components are built by
  `tools/editor-ui`. Its «Sistema» section credits everyone the project builds on, with the licences of what the page carries.
- **A guided installer for Linux, Windows and macOS** (`installer/`, `docs/INSTALLER.md`; tried on both pedals from Linux; not yet run on Windows or macOS): it finds a
  Tank-G v2 or a Tank-B v2, keeps a backup of its flash, installs or updates `tankg_fx`, and goes back to the factory firmware. It reads which pedal
  it is from the flash and refuses another pedal's backup. In Spanish and English.
- **A saturation block in `tankg_fx`, with five kinds** (measured on a Tank-G over USB, 5.5 % of a core whichever the kind; not yet heard): tape, triode, pentode, transformer and
  transistor, each a model of what that kind does (which harmonics, where in the spectrum, how it answers to playing hard), not of a
  particular machine. Drive, a tone that tilts and is flat at noon, level and a clean mix; more drive is not much louder. Changing kind
  does not click, and can be done by a scene or a knob. It can act on a range of frequencies alone, set by a high-pass and a low-pass: what
  is out of it passes through clean. **Presets saved from now on (`TGPE`; `TGPD` before the range) are not read by older firmware or an
  older editor**; older presets load as before, with the block off.
- **Knobs 2 to 15 can be given a function in `tankg_fx`** (tried on a computer only, not yet on a pedal): in the editor's new «Knobs» section, any
  parameter of a block, its switch, or the parallel paths' levels, for each preset; without one they do nothing, as before, and knob 1
  is always the master volume. A knob takes its parameter over when it is turned, not when a preset loads. Turning one marks it in the
  editor. **Presets saved from now on (`TGPC`) are not read by older firmware or an older editor**; older presets load as before, with no functions.
- **The lights of `tankg_fx` can be set in the editor** (tried on a computer only, not yet on a pedal): ten animations for the knob LEDs, over the knobs
  chosen (each LED has a fixed colour and only goes on or off), eight modes for the footswitches' rings, their brightness, and a
  colour of one's own for each switch. The editor draws the pedal with them. They are the same in every preset, and saved in
  spare bytes of the footswitches' record, which older firmware still reads. Until they are changed, the lights are the same as before.
  With a knob animation the indicator over the display is lit green, too: the knob LEDs stayed dark without it.
- **The resonance remover in `tankg_fx` has four fixed cuts, and the editor finds where to put them** (tried on a computer only, not
  yet on a pedal): six seconds of playing mark what stands out whatever the note, any zone can be heard alone, and a press cuts it.
  Each cut has its own width, the automatic cuts can be switched off, and a shelf gives back some highs after them.
  They are in each scene and preset. **Presets saved from now on (`TGPB`) are not read by older firmware or an older editor**; older presets load as before (`TGPA`, of a test build, too),
  with no cuts.
- **Its automatic cuts now act on resonances as wide as an amp's or a cabinet's**: it compared each peak with bins the peak itself
  reached, and behind a fuzz it cut 12 dB of resonance by half a decibel at most.
- **Every block has the level meter in `tankg_fx`'s editor** (tried on a computer only, not yet on a pedal): the panel of whichever block is open shows the
  signal going in and coming out, which only the gate, the fuzz, the equaliser, the resonance remover, the compressor and the Tube
  Screamer had. Only the open block is measured, as before. With an older firmware the other blocks say there is no data.
- **Only knob 1 (master volume) does something in `tankg_fx`**: knob 10 no longer moves the reverb's mix, which is set in the editor.
- **Over Bluetooth the pedals are called «Tank-G» and «Tank-B»**, and say so in every advertisement, not only when asked. Their Bluetooth address
  changes once, so a phone sees them as new and does not show a name it had kept.
- **`tankg_fx` for the Tank-B v2** (not yet run on one): `BOARD=tankb ./build.sh tankg_fx`. Its stock firmware uses the Tank-G v2's pins
  and constants (`docs/TANKB.md`), so only the name changes. The editor connects to either and says which. The Tank-G's binary is the
  same as before, except for its build time.
- **`gx_flash.py` refuses another Tank's backup**: a Tank-G's and a Tank-B's boot heads are the same, so it also compares the OTP sector
  (`restore --other-otp` goes ahead anyway). Two Tanks whose OTP is blank are not told apart.
- **The reverb, the fuzz and the Tube Screamer in `tankg_fx` take less CPU** (measured on a Tank-G over USB, not yet heard): the reverb goes from 8.0 % of
  a core to 6.2, the Big Muff from 10.1 to 9.0, the Fuzz Face from 6.3 to 5.4 and the Tube Screamer from 6.8 to 5.5: fewer copies, two or four samples a turn, and more loads that go together with arithmetic. The output is the same, bit for bit
  (`tests/post_test.sh` runs the pedal's own instructions on a computer).
- **`tankg_fx` takes about 10 points less CPU with an amp capture on** (measured on a Tank-G over USB, not yet heard): NAM at 48 kHz goes from 48 % to
  38 %, a chain of eight blocks from 78 % to 68 %. Its inner loops, the resampler's and the oversampling's now read memory while they
  multiply; the output is the same, bit for bit, also compared on the pedal (`tools/lab`). Nothing changes in presets or captures.
- **The tuner in `tankg_fx` lights one knob LED**, the needle, while out of tune (not yet seen on a pedal); it used to light all the others. In
  tune, as before: the knobs dark, the footswitch rings green.
- **The tuner in `tankg_fx` ignores 50 Hz mains hum** (tried on a computer only, not yet on a pedal): from about -50 dBFS up, hum read as a G 35 cents
  sharp, with the knob LEDs lit and the rings red and nobody playing. Now, up to -30 dBFS, it is no note. The low G (49 Hz) still reads
  down to about -40 dBFS (`tests/tuner_hum_test.c`); a string within some 20 cents of 50 or 100 Hz, only over -30.
- **A Tube Screamer in `tankg_fx`** (runs on the pedal, 7.3 % of a core; not yet judged by ear): the circuit of a TS808 with its parts' values, a new block next to the
  overdrive. Against the circuit in ngspice the difference stays 30 dB or more under the sound (`tests/ts_spice.py`). Drive, tone, level
  and a mix whose clean signal is lined up with the effect. Presets saved by this version (`TGP9`) are not read by earlier ones; it
  reads all the earlier ones.
- **The fuzz's Big Muff in `tankg_fx` is now the circuit of an NYC one** (not yet tried on a pedal): its four transistors, both pairs of
  diodes and the tone control with the parts' values, instead of two generic clippers. Against the circuit in ngspice the difference
  stays 24 dB or more under the sound at playing levels (`tests/muff_spice.py`); the old one's was 4 dB under. Same knobs, presets and
  memory; presets that use it sound different. The Fuzz Face is untouched, bit for bit.
- **RAM freed** (measured on a Tank-G over USB, not yet heard): the main loop's stack goes from 23.75 KiB to 3.75, for every example (they use at most
  0.4 KiB of it, `tankg_fx` 1.1: `tools/stack_use.py` adds it up from the binary, and the status line's `main_stack_free` measures
  it), so there are 452 KiB for data. `tankg_fx` also halves the buffers of its editor's spectrum: 23.8 KiB free, from 0.8. Its presets,
  the same as before, may now grow to the 3840 bytes of their sector instead of 768.
- **A compressor in `tankg_fx`** (measured on a Tank-G over USB, not yet heard): threshold, ratio, attack, release and level, ahead of a fuzz, an
  octave or an amp capture. Its detector holds the peaks for a whole period of a low B, so bass notes come out clean with
  the fastest settings. Presets saved by this version (`TGP8`) are not read by earlier ones; it reads all the earlier ones.
- **Scenes in `tankg_fx`** (measured on a Tank-G over USB, not yet heard): up to four sets of switches and knobs in a preset, changed with one
  press and without a gap in the sound; the ring of each footswitch has its scene's colour. Blocks no longer click when a
  knob jumps a long way. Presets saved by this version (`TGP7`) are not read by earlier ones; it reads all the earlier ones.
- **Presets to a file and back in `tankg_fx`** (not yet tried on a pedal): the editor saves one preset, or all, in a file with
  the NAM captures and cabinets they use, and imports it into free slots without storing twice what the pedal has. The
  pedal now hands over and takes whole objects of its flash (CC 40 to 42, `docs/EDITOR.md`).
- **Cabinet responses in `tankg_fx`** (not yet tried on a pedal): a block that convolves with an impulse response of up to
  93 ms, with no added latency; eight, loaded from `.wav` files in the editor. They are kept at the end of the app area
  (0x5C000), which `runtime/app.ld` now keeps apps out of; `gx_flash.py install` leaves them alone when it finds them.
- **Bluetooth LE MIDI** (tried on a Tank-G): `#define GX_BLE 1` before including the runtime adds it (`runtime/gx_ble.c`, on
  the open stack in `bt/ble`). `tankg_fx` uses it for its editor, whose page now also connects over Web Bluetooth and
  fits a phone's screen; on an iPhone it needs the Bluefy browser (`docs/EDITOR.md`). The status line shows
  `isr_stack_free`.
- **Tank-G desktop editor** (`desktop/`): the `tankg_fx` editor as an application for Linux, Windows and macOS, which
  connects to the pedal by itself and again when it comes back. The page has a «Desconectar» button that frees the MIDI,
  a list of its own for the momentary footswitches, and a language selector (Spanish and English).
- **The Elemental Pro**: M-VAVE's Elemental Pro delay is the same hardware as the Galaxia, and Galaxia SDK firmware, the
  tools and the installer page work on it unchanged (README, `docs/HARDWARE.md`).
- **Install over M-VAVE's firmware, and go back to it**: packages now carry a head built from JieLi's AC79 SDK
  `uboot.boot` (`gx_pkg.py sdk-files` takes it and `cfg_tool.bin` from any Felucca release), which M-VAVE's firmware
  checks before an update: so `gx_update.py` and the installer page can put an SDK firmware on a pedal still running
  M-VAVE's firmware, with no bootloader, backup or sudo. M-VAVE's official packages (`Galaxia.fwsc`, `ELEMENTAL PRO.fwsc`,
  known by their SHA-256) go back on the same way. Tested on an Elemental Pro, M-VAVE's delay on the same board, which
  takes the same firmware. `tools/gx_install_page.py` makes the installer page with firmwares built in.
- **Finding the pedal**: `gx_update.py` and the installer page look only for ports named "Galaxia" by default. If a
  firmware's USB name leaves that out, use `--port NAME` or the page's port field; `GX_PORTS=NAME` keeps `gx_update.py` finding
  it when you install from one firmware to another.
- **Install from a web page (experimental)**: `docs/installer/` does what `gx_update.py` does, from Chrome or Edge over
  Web MIDI. `tests/web_update_test.mjs` runs it against a simulated pedal and checks its bytes against the Python tool.
- **The second core (experimental)**: `#define GX_CPU1 1` before including the runtime starts the chip's second
  core at power-on (felucca-bsp's `fm1_cpu1.h`, from Melodee); `fm1_cpu1_run(fn, arg)` hands it a job and
  `fm1_cpu1_wait()` waits for it. A misread, a fault or a late job retires it and the firmware goes on with one
  core (`FM1_CPU1_FALLBACK 1`). `examples/cpu1bench` measures it: on a Galaxia, a filter load split across the two
  cores ran 1.95 times as fast (64 biquads a channel: 41.5 % of the audio block on one core, 21.3 % on two), and
  in verify mode about 41,000 jobs under full load with USB audio running matched CPU0's results bit for bit.
- **Polarity**: the Galaxia's input and output stages each invert, so the effect saw an inverted input, the USB
  recording was inverted, and audio played over USB came out of the jacks inverted (jack to jack it was upright).
  The runtime now undoes both: jack to jack is unchanged, and USB audio agrees with the jacks both ways.
- **No glitch on the first start after an update**: the firmware erases the staged update loader before the audio
  starts, not after. The erase (five flash sectors) stalled everything and cost an audio block on the first start
  after every update over MIDI.
- **USB recording holds at high load fixed**: the USB audio input keeps a whole audio half more in hand
  (felucca-bsp's `FELUCCA_UAC_DEEP`). An effect using more than about 60 % of the audio block ran it dry and the
  recording repeated frames, heard as crackle in the recording only (an effect at 71 %: some 800 holds in
  25 s). It costs 2 KB of RAM and 2.9 ms more latency to the computer.
- **Example effects run from flash**: the multifx effects and the reverb example no longer put their code in RAM
  (`.ram_text`), which measured slower for every one of them, the code's fetches competing with the effect's own
  reads of its buffers. With a 440 Hz tone in, the whole pedal's load went from 27 % to 16 % on the plate, 12 % to
  7 % on the chorus, 9 % to 6 % on the delay; the reverb example from 13 % to 12 %.
- **Saved settings** (`gx_settings_load`, `gx_settings_save`): up to 26 bytes kept across power-off and updates
  over MIDI, written a second after the last change in steps short enough not to cost any audio.

- **USB audio input no longer choppy**: the audio interrupt now runs below TIMER5, whose USB service nests in the
  render (as Felucca does). Before, a heavy effect blocked it long enough to miss USB frames: 13 % of packets
  at the plate reverb's 27 % load, heard as choppy audio and a growing delay. Now none missed; Mac to pedal to
  Mac measured at 8.9 ms with no gaps. The status line shows the USB audio input's counters while a computer
  records.
- **Knob hysteresis** (`gx_knob_steady` in `gx_board.h`): a knob left alone gives a steady value. A knob's
  reading wanders by a few counts, and a delay time that follows it warbled. The reverb and multifx examples
  use it.

- **USB audio on macOS 13-15**: felucca-bsp updated to cd76d43 for `FELUCCA_UAC_MIDI_LAST` (the audio streaming
  interfaces right after audio control, MIDI last; Felucca #67); the runtime turns it on, with the streams first
  in the collection. The pedal now appears in macOS 15.8 as a 2-in, 2-out audio device (it did not before).
  Two apps can still keep it away: Chrome holding the device open, and Focusrite Control's background service.

- **Example `multifx`**: nine effects on the selector (digital delay, tape echo, ping-pong delay, chorus,
  flanger, phaser, tremolo/auto-pan, plate reverb after Dattorro, lo-fi), one file each, sharing one memory
  arena; tap tempo, bypass, MIDI CCs, console overrides. `tests/mfx_render.c` renders them on a computer and
  checks every effect at its knob extremes. On a pedal: 5 to 27 % of the audio block, none late.

- **Build on macOS**: `build.sh` runs itself in a `linux/amd64` Docker container where JieLi's toolchain cannot
  run (Docker Desktop, OrbStack or Colima); `get_toolchain.sh` works on macOS. Tested on an Apple silicon Mac
  with Colima and Rosetta: every example and the update loader identical to the Linux builds.

- **Updates over USB MIDI** (experimental; works on a pedal: the reverb and a second firmware installed this way, about half a minute each): SDK firmware answers the update protocol
  of M-VAVE's own updater (felucca-bsp's `chip/ota.c`); `tools/gx_pkg.py` makes a package, `tools/gx_update.py`
  installs it with no bootloader or sudo. A Galaxia update loader (`loader/gx_loader.c`, from felucca-bsp's) is
  built with every example. The firmware's identity is `SDK-Galaxia_900` (`GX_UPDATE_ID`); console `d` makes the
  next update a dry run. Checked on the desktop: felucca-bsp's device code, fed a package, leaves the flash
  byte for byte as `gx_flash.py install` does (`tests/update_test.py` covers the host side).
- **Install from macOS**: `gx_flash.py` drives the bootloader over libusb on a Mac (run with sudo; macOS's
  disk driver holds the device otherwise). Backup and install tested on an Apple silicon Mac. Files
  written under sudo belong to the user who ran it.

## 0.1.0 (2026-10-31)

The first release.

- **Board support** for the M-VAVE Galaxia (board PD49 V03) on felucca-bsp: the audio link to its
  converter (stereo in and out, 44.1 kHz), the five knobs and the nine-position selector, both
  footswitches, the input jack detects and the two-colour LED. Every pin checked on a real pedal.
- **Runtime**: USB MIDI, USB audio both ways and a serial console; the watchdog, a fault report, and a
  boot guard that drops a firmware that cannot start into the bootloader. Five hooks for an effect.
- **Examples**: `passthrough`, `reverb` (an 8-line feedback delay network) and `diag` (audio link checks).
- **Tools**: back up, install, restore and restart firmware over USB through the chip's ROM bootloader
  (Linux); fetch JieLi's toolchain. No M-VAVE or JieLi files ship: images reuse the pedal's own boot
  loader and settings from the user's backup.
- **Measured** on a pedal through an audio interface: both channels clean in both directions.

Fixed before release: the audio double buffer used the FM-1's half flag (a 172 Hz chop on input and
output); the boot guard misread random memory after power-up, so a firmware did not start from
power-off; the selector's unevenly spaced detents.
