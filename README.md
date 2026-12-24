# TankRig

Unofficial firmware for the **M-VAVE Tank-G v2** and **Tank-B v2** pedals (JieLi AC791N). It turns them into a multi-effects with NAM
captures, cabinet IRs, presets and scenes, edited from a computer or a phone.

**[Open the web editor](https://hellmer.github.io/TankRig/)** · [Download the installer](https://github.com/hellmer/TankRig/releases)

![The editor, with a chain of seven blocks](docs/img/editor-chain.png)

> [!WARNING]
> Unofficial, experimental software, with no warranty (sections 6 and 7 of the [licence](LICENSE)). Installing firmware that
> M-VAVE did not write can leave the pedal not working and void its warranty. Not affiliated with M-VAVE or JieLi.
> **Back up the factory firmware before anything else**: it is the only way back to it. Do not publish that backup: it is M-VAVE's
> firmware and holds data unique to your unit.

**Contents:** [Features](#features) · [Install](#install) · [First steps](#first-steps) ·
[Editor tutorial](#editor-tutorial) · [Update](#update) ·
[Go back to the factory firmware](#go-back-to-the-factory-firmware) · [Troubleshooting](#troubleshooting) ·
[Status](#status) · [Build](#build) · [Documentation](#documentation) · [Credits](#credits)

## Features

### Effects

Up to 8 blocks at a time, in any order. Each one can be in the chain once.

| Block | What it does |
|---|---|
| Noise gate | Silence between notes: threshold, release and how far it closes |
| Compressor | Threshold, ratio, attack, release and level |
| Overdrive | Soft saturation: drive, tone and level |
| Tube Screamer | The circuit of the TS808 |
| Saturation | Tape, triode, pentode, transformer or transistor; it can act on a range of frequencies alone |
| Fuzz | Big Muff (the circuit of the NYC one) or Fuzz Face |
| Lo-fi | Fewer bits and a lower sample rate, with drive |
| NAM | Your captured amp, from a `.nam` file (A2) |
| Cabinet | Your speaker, from a `.wav` IR of up to 93 ms |
| Equalizer | Parametric, 4 bands; you drag the points on the curve, over the live spectrum |
| Anti-resonance | Removes peaks and fizz: automatic cuts and up to four fixed ones, which the editor helps you find |
| Pitch | From −24 to +24 semitones, made with a bass's low notes in mind too |
| Delay | From 40 ms to 1.2 s, with a tone control for the repeats and tap tempo |
| Reverb | From a short room to an enormous one, with predelay |

Outside the chain there are always an output limiter, which prevents digital clipping, and a hum remover, which closes the input
in silence and can be switched off in **System**.

### Chain, presets and scenes

- **Two parallel paths**, A and B, each with its level: an octave with fuzz on one and a clean amp on the other, for example.
- **15 presets**, each with its chain, settings, capture, cabinet and footswitches.
- **Up to 4 scenes per preset**: one press changes several blocks at once, without cutting off the delay's or the reverb's tails.
- **16 NAM captures and 8 cabinets** kept in the pedal.
- **Export and import** presets as files, with their captures and cabinets inside.

![Two parallel paths](docs/img/editor-parallel.png)

### On the pedal

- **Four configurable footswitches** (A–D), with tap, double tap, long press or momentary: switch a block, change preset or scene,
  mute, tap tempo or tuner.
- **Knob 1**: master volume. **Knobs 2 to 15**: whatever you choose, for each preset.
- **Tuner**, from 30 Hz (the low B of a 5-string bass), with the note on the display and the lights in red or green.
- **Lights to choose**: animations for the knobs, and mode, brightness and colour of the footswitch rings.

### Editor

- In the browser, as a desktop app, or on a phone over Bluetooth. In English and Spanish.
- It shows the CPU and memory each block takes, and the level in and out of the one you have open.

![The equalizer, with the signal's spectrum](docs/img/editor-equalizer.png)

### What it does not do

- It is not a USB audio interface: only the editor's messages go over USB.
- It does not change preset on MIDI messages (Program Change) from other gear.
- The pedal's audio runs at 44.1 kHz. NAM captures made at 48 kHz are converted inside their block.
- The Tank-B **v1** and M-VAVE's other pedals cannot run this firmware.

## Install

### Before you start

- A Tank-G **v2** or a Tank-B **v2**, and only that pedal connected.
- A USB **data** cable; charge-only cables do not work.
- Turn the amplifier down or take your headphones off.
- Close the editor and any program that uses the pedal's MIDI.
- If it runs UltraRig, go back to the factory firmware with UltraRig's own installer first: UltraRig does not let the pedal enter
  install mode.

### With the installer (recommended)

1. Download yours from [Releases](https://github.com/hellmer/TankRig/releases):

   | System | File | How to open it |
   |---|---|---|
   | Linux (x86-64) | `TankRig-Installer-…-linux-x86_64.AppImage` | Make it executable (`chmod +x`) and open it |
   | Windows (x64) | `TankRig-Installer-…-win-x64.zip` | Unzip it and open `TankRig Installer.exe`. If SmartScreen warns you: “More info”, “Run anyway” |
   | macOS (Apple silicon) | `TankRig-Installer-…-mac-arm64.zip` | Unzip it and open it. If macOS blocks it: System Settings, Privacy & Security, “Open Anyway” |
   | macOS (Intel) | `TankRig-Installer-…-mac-x64.zip` | The same |

   The packages carry no developer signature, hence the warnings. **On Windows and macOS it has not been tried yet.**
2. Connect the pedal over USB. The program recognises which one it is.
3. Press **Install TankRig** and accept the permission your system asks for. If Windows offers to format a disk, press “Cancel”; if
   macOS says it cannot read a disk, “Ignore”. That is the pedal in install mode.
4. Do not unplug it until it finishes. Before writing, it saves the factory backup in the `TankRig` folder of your Documents.
5. **Copy that file somewhere else too.** It belongs to that pedal alone: do not use it on another.

![The installer, with a Tank-G v2 found](docs/img/installer.png)

More detail: [docs/INSTALLER.md](docs/INSTALLER.md).

### From the terminal (Linux)

You need the firmware [built](#build). Run the commands in the repository's folder.

1. Dependencies. Arch and derivatives: `sudo pacman -S --needed python-yaml python-crcmod alsa-utils`. Debian and Ubuntu:
   `sudo apt install python3-yaml python3-crcmod alsa-utils`.
2. Access to the pedal, once:

   ```
   printf '%s\n' 'SUBSYSTEMS=="usb", ATTRS{idVendor}=="4c4a", TAG+="uaccess"' \
       'SUBSYSTEMS=="usb", ATTRS{idVendor}=="3654", TAG+="uaccess"' \
       'SUBSYSTEMS=="usb", ATTRS{idVendor}=="1209", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/70-tankrig.rules
   sudo udevadm control --reload-rules; sudo udevadm trigger
   sudo modprobe sg
   ```
3. Put the pedal in install mode and save the factory backup:

   ```
   python3 tools/gx_softkey.py
   python3 tools/gx_flash.py backup factory_backup.bin
   ```

   If it does not find the pedal, look up its number with `amidi -l` and pass it: `python3 tools/gx_softkey.py --port /dev/snd/midiC1D0`.
4. The backup restarts the pedal, so put it back in install mode and install. For the Tank-G:

   ```
   python3 tools/gx_softkey.py
   python3 tools/gx_flash.py install build/tankg_fx/tankg_fx.bin factory_backup.bin
   ```

   For the Tank-B:

   ```
   python3 tools/gx_softkey.py
   python3 tools/gx_flash.py install build/tankg_fx-tankb/tankg_fx-tankb.bin factory_backup.bin
   ```

   Always use that same pedal's backup. The program writes, checks what it wrote and restarts the pedal.

## First steps

### 1. Open the editor

- **In the browser**: <https://hellmer.github.io/TankRig/>, in Chrome, Chromium or Edge (Firefox and Safari do not work).
- **On a phone or tablet**, over Bluetooth: [iPhone and iPad](#iphone-and-ipad), [Android](#android).
- **Desktop app**: made with `npm ci` and `npm run dist` in `desktop/` ([how](docs/EDITOR.md#desktop-app)).

On a computer, connect the pedal over USB, press **Connect** and accept the MIDI permission.

#### iPhone and iPad

Safari and Chrome cannot use Bluetooth in web pages on iOS, so you need Bluefy, a free browser that can.

1. Install [Bluefy](https://apps.apple.com/app/id1492822055) from the App Store.
2. Turn on the phone's Bluetooth and the pedal, and stay near it.
3. Open Bluefy and type `hellmer.github.io/TankRig` in its address bar. If iOS asks whether Bluefy may use Bluetooth, allow it.
4. Press **Connect** and choose “Tank-G” or “Tank-B” in the list.

#### Android

1. Turn on the phone's Bluetooth and the pedal, and stay near it.
2. Open <https://hellmer.github.io/TankRig/> in Chrome.
3. Press **Bluetooth**, not “Connect”, which is for USB. If Chrome asks for permission to find nearby devices, allow it. On Android 11 or
   earlier, the permission is the location one, and location has to be on.
4. Choose “Tank-G” or “Tank-B” in the list and press “Pair”.

#### On either of them

- Do not pair the pedal in the phone's settings: it is chosen inside the editor.
- If the pedal is not in the list, close the editor wherever else it is connected over Bluetooth: the pedal takes one connection at a time.
- The narrow screen leaves out the volume slider: use knob 1.
- Loading a NAM capture takes longer than over USB.
- The pedal has no Bluetooth password: anyone nearby with the editor can connect.

### 2. The controls, freshly installed

| Control | Function |
|---|---|
| Knob 1 | Master volume |
| Knobs 2 to 15 | Nothing, until you give them a function |
| Footswitch A | Overdrive |
| Footswitch B | Delay |
| Footswitch C | Reverb |
| Footswitch D | Mute |

To build your first sound, follow the [tutorial](#editor-tutorial).

## Editor tutorial

From a freshly installed pedal to a preset you can play live: a clean verse, a chorus with overdrive and delay, and the changes under your foot. You need
the pedal [connected to the editor](#1-open-the-editor). For steps 3 and 4 you also need an amp capture and a cabinet; without them, skip
those steps.

### 1. Know the screen

- **Left**: the sections. **Chain** is where you build the sound.
- **Top**: the preset in use, the volume and **Mute**.
- **Bottom**: the connection, the CPU, the memory for blocks and the language.

What you do is heard at once. **Nothing is kept until you save a preset** (step 8), except the lights, which save themselves.

### 2. Build the chain

The signal goes from left to right, through up to 8 blocks. A freshly installed pedal has Pitch, Overdrive, NAM, Delay and Reverb.

1. In **Chain**, press the **×** on Pitch to take it out.
2. In the list on the left, click **Noise gate** and **Cabinet**. They are added at the end, switched off.
3. Drag them by their name to this order: Noise gate, Overdrive, NAM, Cabinet, Delay, Reverb. The **←** and **→** buttons in a block's
   panel move it too.
4. Switch on Noise gate, NAM and Cabinet with the switch in their corner. Leave the other three off for now.

### 3. Load an amp

The NAM block plays captures of real amps, in `.nam` files of type **A2**. You can find them on [TONE3000](https://www.tone3000.com).

1. In **Captures**, press **Load a .nam file…** and choose yours. When the pedal has it, it says “In use”.
2. If the capture includes the cabinet, take the Cabinet block out of the chain and skip step 4.

### 4. Load a cabinet

A capture of the amp alone sounds harsh without a speaker. The Cabinet block adds one from an impulse response (IR), a `.wav` file.

In **Cabinets**, press **Load .wav files…** and choose one or several. The last one loaded stays in use; **Use** changes to another.

### 5. Adjust the blocks

1. Back in **Chain**, click a block's name to open its controls below.
2. Drag a knob up or down. With Shift it moves finer, and a double click returns it to its initial value.
3. In Noise gate, raise **Threshold** until the noise goes away when you are not playing, without cutting off your notes.
4. Switch on Overdrive, set **Drive**, **Tone** and **Level**, and switch it off again. Do the same with Delay.

If the CPU at the bottom gets close to 100 %, take out or switch off a block.

### 6. Make the chorus with a scene

A scene is another set of switches and settings for the same chain. Changing scene does not cut off the delay's or the reverb's tails.

1. What you have now is scene 1, the verse. Press **+ Add scene**: scene 2 starts as a copy and is the one you hear.
2. Switch on Overdrive and Delay. That is the chorus.
3. Press **1** and **2** to compare them. What you change now stays in the scene you are in.

![Scene 2, with the overdrive and the delay on](docs/img/tutorial-scenes.png)

### 7. Give the footswitches and knobs a job

1. In **Footswitches**, set **Tap** on C to **Next scene**. Each press now goes from verse to chorus and back.
2. Set **Long press** on D to **Tuner**. A tap on D still mutes.
3. In **Knobs**, choose Overdrive's **Drive** for knob 2. Its control in the editor now shows “K2”.

**Momentary** is for an effect that sounds only while you hold the footswitch down.

![The footswitches, with the scene change on C and the tuner on D](docs/img/tutorial-footswitches.png)

### 8. Save it

1. In **Presets**, write a name and press **Save here** on an empty slot. The chain, both scenes, the capture, the cabinet, the footswitches
   and the knobs are saved.
2. For later changes, press **Save** at the top and, when it asks **Replace?**, press it again.

The pedal no longer needs the computer: at power-on, the last preset you loaded or saved comes back,
in scene 1.

### 9. Tune up and make a backup

- Hold D down, play a string, and tune until the lights turn green. While you tune, the output is silent. Any footswitch turns the tuner off.
- In **Presets**, **Export all** saves every preset to a file, with its captures and cabinets. **Import…** brings them back, on this pedal
  or on another.

### Going further

- **Two amps or effects at once**: **Split in parallel**, in Chain, makes two paths, A and B ([how](docs/EDITOR.md#two-parallel-paths)).
- **Harsh or whistling notes**: put the Anti-resonance block after the cabinet and press **Find resonances** while you play.
- **Colours and animations**: the **Lights** section.

The editor's manual, section by section: [docs/EDITOR.md](docs/EDITOR.md).

## Update

Open the new version's installer and press **Update TankRig**, or repeat step 4 of the
terminal with the new firmware. Presets, captures and cabinets are kept. Older firmware does not read presets saved with newer
firmware; export them first if you are going to try versions.

## Go back to the factory firmware

**This erases the pedal's presets, captures and cabinets**: export them from the editor first if you want them.

- With the installer: **Go back to the factory firmware**, and choose that pedal's backup.
- From the terminal: `python3 tools/gx_softkey.py`, then `python3 tools/gx_flash.py restore factory_backup.bin`.

## Troubleshooting

| What happens | What to do |
|---|---|
| The pedal does not show up | Try another cable, a data one, and plug it straight into the computer, without a USB hub |
| The MIDI port is busy | Close the editor and other audio programs. Only one can use the pedal at a time |
| The installation stops halfway | Do not unplug the pedal, and write again. If you already have, plug it back in and try again with the installer |
| `gx_flash.py` does not find the pedal | Run `sudo modprobe sg` and `gx_softkey.py` again |
| The editor says the pedal was running out of CPU | Remove blocks or switch off “Run at 48 kHz” in NAM |
| A block cannot be added | There is no memory left: remove another from the chain |

## Status

In development, tried on one unit of each pedal.

| Part | Status |
|---|---|
| Tank-G v2 and Tank-B v2 | Installed and running |
| CPU of the effects | Measured on the pedal ([docs/OPTIMIZATION.md](docs/OPTIMIZATION.md)) |
| Sound | Many of the blocks, above all the newest, still have to be judged by ear |
| Factory backup and going back to it | Tried from the terminal on a Tank-G, on Linux; on the Tank-B, only the backup |
| Installer | Tried from Linux on both pedals, updating; still to be tried from the factory firmware, going back to it, and on Windows and macOS |

Feature by feature: [docs/FEATURES.md](docs/FEATURES.md). Changes: [CHANGELOG.md](CHANGELOG.md).

## Build

Linux x86-64 (on macOS, `build.sh` uses Docker, as in GalaxiaSDK):

```
git clone --recurse-submodules https://github.com/hellmer/TankRig.git
cd TankRig
tools/get_toolchain.sh                                                      # -> ~/.jieli/toolchain
JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx                      # Tank-G
env BOARD=tankb JIELI_TOOLCHAIN=~/.jieli/toolchain ./build.sh tankg_fx      # Tank-B
```

They come out in `build/tankg_fx/tankg_fx.bin` and `build/tankg_fx-tankb/tankg_fx-tankb.bin` (`tankg_fx` is the firmware's name in the
code, for both pedals). The installer's packages: [docs/INSTALLER.md](docs/INSTALLER.md#making-the-packages).

| Folder | What is in it |
|---|---|
| `examples/tankg_fx/` | The multi-effects |
| `tools/editor/`, `desktop/` | The editor and its desktop app |
| `installer/` | The installer |
| `boards/`, `runtime/`, `bt/` | The boards, start-up and USB, and Bluetooth |
| `tools/` | Backup, installation and table generators |
| `tests/` | Tests on the computer, with a simulated pedal |

The project starts from [GalaxiaSDK](https://github.com/dhilowitz/GalaxiaSDK) `60820d5`, David Hilowitz's unofficial SDK for the M-VAVE
Galaxia pedal, which has the same chip, on top of [felucca-bsp](https://github.com/hugelton/felucca-bsp). Its original documentation is in
[docs/GALAXIA_SDK_README.md](docs/GALAXIA_SDK_README.md).

## Documentation

- [EDITOR.md](docs/EDITOR.md): the editor's manual and the MIDI protocol.
- [INSTALLER.md](docs/INSTALLER.md): what the installer does, step by step.
- [FEATURES.md](docs/FEATURES.md): what there is, what is missing and what has been tried.
- [OPTIMIZATION.md](docs/OPTIMIZATION.md): CPU and memory of each block.
- [TANKG.md](docs/TANKG.md) and [TANKB.md](docs/TANKB.md): notes on each pedal (chip, pins, flash).

## Credits

- [TOTEMui](https://totem.iltim.as), by Iltimas Doha: the editor's looks and controls.
- [Departure Mono](https://departuremono.com), by Helena Zhang: the font.
- [Svelte](https://svelte.dev), by the Svelte Contributors: what TOTEMui's controls run on.
- [GalaxiaSDK](https://github.com/dhilowitz/GalaxiaSDK), by David Hilowitz: the firmware's base, the reverb and the lo-fi.
- [felucca-bsp](https://github.com/hugelton/felucca-bsp), by Leo Kuroshita, Charles Vestal and Kerem Kilic: the chip, USB and start-up.
- [optimist](https://github.com/w0ts/optimist) and [fm1-base](https://github.com/charlesvestal/fm1-base), by Henri David and Charles Vestal: the pedal's Bluetooth.
- [jl-uboot-tool](https://github.com/kagaimiq/jl-uboot-tool), by Andrey Grigoryev (kagaimiq): the chip's install mode.
- [MvaveFM1Unbricker](https://github.com/Quixotic7/MvaveFM1Unbricker), by Michael P Jones: how to get into the pedal's memory.
- [FM-1-RE](https://github.com/AL-255/FM-1-RE), by AL-255: the study of the FM-1, of the same family.
- [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore), by Steven Atkinson: the shape of the NAM models.
- [Audio EQ Cookbook](https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html), by Robert Bristow-Johnson: the equalizer's formulas.
- YIN, by Alain de Cheveigné and Hideki Kawahara: the tuner's method.
- [ElectroSmash](https://www.electrosmash.com): the circuits of the Big Muff and the Tube Screamer, analysed.
- [M-VAVE FM1 Open SDK](https://github.com/m-vave/fm1_open), by Andrey Grigoryev and M-VAVE: the format of the firmware packages.

The licences, and what is used from each, are in [NOTICE](NOTICE). The editor's own are also in its System section.

## Licence

MPL-2.0, like GalaxiaSDK and felucca-bsp.
