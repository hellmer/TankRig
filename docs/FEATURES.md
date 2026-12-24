# Features: what we have and what is missing

Compared with UltraRig's list of features (Alpha 14). We only copy ideas: its licence does not allow using its
code. Updated on 24 Dec 2026, firmware `tankg_fx`, protocol v4.

Status: **Done** (it works in the firmware), **Partial**, **Missing**, **Does not apply**. “Tried on the computer”
means with tests on the PC (output compared bit by bit, a simulated flash, the editor with a simulated
pedal); the last column says what has not been heard or measured on the real pedal yet.

## 1. Installation, safety and recovery

| Feature | Status | How we have it | On the pedal |
|---|---|---|---|
| Full 1 MiB backup before touching anything | Done | `tools/gx_flash.py backup`, identical to that of UltraRig's installer | Tried |
| Going back to the factory firmware | Done | `gx_flash.py restore` with the backup | Tried |
| Bootloader untouched, entering over USB without opening the pedal | Done | MIDI soft key (`gx_softkey.py`) and JieLi's ROM | Tried |
| Not touching the unique data (OTP 0xBE000) | Done | the installer and the firmware do not write outside their zones | Tried |
| Watchdog | Partial | that of GalaxiaSDK's runtime | Not tried |
| Safe mode after failed starts | Missing | felucca-bsp has a boot guard; not enabled on the Tank-G | — |
| Checking model and version before installing | Done | the installer reads the model in the pedal's flash and does not mix the Tank-G's and the Tank-B's backups | It recognises both real pedals; refusing backups, with a simulated pedal |
| Guided installer for Linux, Windows and macOS | Partial | `installer/` ([INSTALLER.md](INSTALLER.md)): factory backup, install, update and go back to factory, for both pedals | Tried on both pedals from Linux (updating); still to install from the factory firmware and go back to it on a real pedal; never run on Windows or macOS |

## 2. Audio engine and captures

| Feature | Status | How we have it | On the pedal |
|---|---|---|---|
| Native NAM A2-Lite (`.nam` without converting) | Done | our own engine (`fx_nam.c`) in integers, with the error between 61 and 72 dB below the sound in seven captures (strong signal). The pedal's total load with two cores (23 Dec): 33 % at 44.1 kHz and 40 % at 48 kHz (57 % with drive, delay, reverb and pitch as well). With one alone it has not been measured again | Measured; not heard |
| 48 kHz captures | Partial | the NAM block resamples 44.1→48→44.1 kHz; the rest of the chain stays at 44.1 kHz | Not heard |
| All the audio at 48 kHz | Missing | the codec's clock runs at 44.1 kHz; the audio PLL would have to change | — |
| Bank of captures in the pedal | Done | 16 captures (UltraRig: 15) | Not tried |
| Full Rig captures (amp + cabinet) | Done | an A2 `.nam` with the cabinet included loads the same way | Not heard |
| Second core for NAM | Done | a two-stage pipeline, output identical bit for bit; if the core fails it carries on with one. 4 steps per block (on two cores NAM runs 0.73 ms late) | Measured: 10 min without failures |
| Oversampling in distortions, “Ease it” | Partial | the fuzz, the Tube Screamer and the saturation run at 2x; the overdrive has no oversampling | — |

## 3. Cabinets (IR)

| Feature | Status | How we have it | On the pedal |
|---|---|---|---|
| Loading your own `.wav` IRs | Done | Cabinet block (`fx_ir.c`): partitioned convolution, no added latency, 68 KiB of the pool; the error stays in the last bit of the 24-bit output. The editor reads `.wav` of any sample rate (8 to 64 bits), removes the silence at the start, converts them to the pedal's rate and evens out their volume; several at once. In mono, like NAM: best before the reverb | Measured on the pedal (22 Dec 2026): 10.8 % CPU with a 93 ms IR, no late blocks; it survives restarting and reinstalling. Still to be heard, and measured together with delay, reverb or at 48 kHz |
| Bank of 8 IRs, up to 85 ms | Done | 8 slots of up to 93 ms (4096 samples of 24 bits), with a name; each preset remembers its own | Not tried |

## 4. Effects chain

| Feature | Status | How we have it | On the pedal |
|---|---|---|---|
| Blocks in any order | Done | drag them in the editor; putting in a block already there swaps them | Not tried since v4 |
| Blocks per sound | Partial | 8 at a time (UltraRig: 16), also limited by the 383 KiB of memory | Not tried |
| Memory only for the chain's blocks | Done | a shared pool; the editor disables those that do not fit | Not tried |
| Effects available | Partial | 14: overdrive, Tube Screamer, saturation, delay, reverb, NAM, cabinet (IR), pitch shifter, lo-fi, noise gate, fuzz, equalizer, anti-resonance, compressor (UltraRig: 40). Chorus, flanger, phaser, tremolo, tape echo, ping-pong and plate were removed on 2026-12-22 (they are still in git's history) | The new ones, not heard |
| Classic pedals (TS9, Klon, RAT, Big Muff, Fuzz Face…) | Partial | Tube Screamer (`fx_m_ts.c`: the TS808's circuit, compared with its SPICE simulation; on the pedal, 55 ‰ CPU), a generic overdrive and a fuzz with two kinds, Big Muff (the NYC's circuit, compared with its SPICE simulation) and Fuzz Face, generic (`fx_m_fuzz.c`: 2x oversampling and antialiased clipping); Klon and RAT are missing | Not heard |
| Saturation | Done | `fx_m_sat.c`: tape, triode, pentode, transformer and transistor, with drive, tone, level and mix; 2x oversampling and antialiasing. It can saturate a range of frequencies alone (high-pass and low-pass): what is outside passes clean. Models of what each kind does, not of a particular machine; the tape has no hysteresis | Measured on the pedal (23 Dec 2026): 5.5 % CPU, 6.8 % with both limits of the range; not heard |
| Noise gate | Done | `fx_m_gate.c`: threshold, release and how far it closes; 6 dB of hysteresis and 40 ms of hold, without cutting a low B that dies away | Not heard |
| Removing the hum in silence | Done | `fx_hum.c`, before the chain, on from the start and for every preset (a switch in the editor's “System” section): it learns the noise level by itself in 1 s of silence and closes the input; it tells the 50 Hz hum from a note (it compares with what sounded 80 ms before), so it does not cut a note that dies away below the hum. While you play, the hum is still underneath. It does not remove noise from the analogue output, the power supply or the amp | Installed: it learns the real noise and closes; not heard |
| NAM silent in silence | Done | after 0.25 s of silence at the block's input, its output fades to zero: before, it left a faint whistle at multiples of 344.5 Hz (the rounding of its 16-bit layers, which repeats in every sub-block) | Measured on the pedal: output at exactly zero in silence |
| View in the editor | Done | with the block's panel open: the equalizer shows behind the curve the spectrum of what comes in (line) and what goes out (filled); the anti-resonance, the same in its own graph; every block, a meter of input (peak and RMS) and output; the gate, with its threshold and whether it is open. On the pedal, some 2 ‰ and 12 KiB of the blocks' pool (383 KiB now) | Not seen with a signal |
| Output limiter | Done | the output never goes above −0.2 dBFS: a peak above it lowers the gain at once (both sides alike) and it comes back in some 50 ms; no added latency; 2 ‰ | Not heard |
| No clicks on changes | Done | NAM and the pitch fade in 12 ms when switched on and off; NAM starts from silence (not with what it heard last time); when changing capture the previous one fades to silence before the new one loads, and loading does not let the dry signal through; changing 44.1/48 kHz fades and starts again; a new order of the chain fades 12 ms each way | Not heard |
| Equalizer | Done | `fx_m_eq.c` (CPU: flat 3 ‰, each band moved some 4 ‰ more, all four 19 ‰), parametric: low shelf (30–500 Hz), two bells (40 Hz–10 kHz, Q 0.3–8) and high shelf (1–12 kHz), ±15 dB, and output level. In the editor you drag the four points on the curve | Not heard |
| Anti-resonance (removing fizz and whistles, as plugins like OffFizzer do) | Done | `fx_m_dereso.c`, our own design: every 11.6 ms it looks at the spectrum (256-point FFT), finds up to 4 narrow peaks that stand out from what is around them (a third of an octave on each side) and cuts them with narrow filters while they are there. Besides, four fixed cuts (100 Hz–12 kHz, up to −24 dB, each with its Q) and a high boost at the end, to bring back brightness. The editor helps to place them: in 6 s of notes it finds the resonances that do not move with them, and it lets you hear alone the zone you choose (`tests/res_editor_test.mjs`) | Not heard |
| Compressor | Done | `fx_m_comp.c`: threshold, ratio, attack, release and level, with a soft knee of 6 dB; the level it measures is the peak of the last 33 to 44 ms (a whole period of the low B), so a low note comes out clean even with the fastest times; no added latency; in the editor, how much it compresses and the threshold over the level | Tried on the computer (`tests/comp_test.c`). Installed: 0.9 % CPU; not heard |
| Wah, Whammy | Missing | | — |
| Parallel chains A/B | Done | a stretch of the chain splits into two paths with a level each, and B's phase can be inverted; NAM's and the fuzz's delays are matched so that no frequencies cancel; 3 KiB of the pool, only when split. In series, output identical bit for bit to what it was before | Installed: 1.3 % CPU when split (pitch on A, NAM on B: 57.0 → 58.5 % in total); not heard |
| L/R “Wide” | Missing | the two paths are added together; they do not go one to each output | — |
| Bass tools (6-band EQ, crossover) | Missing | (the tuner does reach the low B) | — |
| CPU and memory optimisation | Done, a standing rule | [OPTIMIZATION.md](OPTIMIZATION.md); per-block meters in the editor; `tools/tg_cpu.py` | All measured except the cabinet with other blocks (23 Dec): eight blocks with NAM at 48 kHz, 63 % on average and 68 % at the peak |

## 5. Stereo

| Feature | Status | How we have it | On the pedal |
|---|---|---|---|
| Stereo effects | Done | the reverb opens to stereo; before it, a single channel is computed | Not heard |
| Stereo output on headphones, a switch per preset | Partial | the two outputs carry L and R; there is no mono/stereo switch | Not checked |

## 6. Live use and control

| Feature | Status | How we have it | On the pedal |
|---|---|---|---|
| Presets | Done | 15 (UltraRig: 32), with chain, parameters, capture, cabinet, footswitches and knobs; the last one comes back at power-up | They survive restarting and updating |
| Scenes per preset | Done | up to 4: switches, settings and the paths' levels, with the same chain, capture and cabinet; with the footswitches (a fixed scene, next, previous) or in the editor; without cutting off tails or loading anything; a number on the display and a colour on the rings | Measured over USB: no late audio blocks on changing, and they are saved and loaded identical; still to be heard, and to use the footswitches, the lights and the display |
| Configurable footswitches: tap, double, long, momentary | Done | per preset, except the preset changes, which are global; in the editor, momentary has its own list | Not tried |
| Footswitch LED colours | Done | 3 LEDs per footswitch: the colour of the block its tap switches (bright on, dim off), red the mute, white the preset changes, yellow the tap tempo, cyan the tuner; red or green when tuning | Green, seen on the four rings; the rest matches the factory firmware |
| Tap tempo | Done | the delay | Not tried |
| Tuner | Done | YIN, 30 Hz to 1.4 kHz, ±0.2 cents on the computer; it does not take the 50 Hz mains hum for a note; it silences the output; a button and a footswitch action; on the pedal, the note on the display (dot = sharp); the knob LEDs (of a fixed colour) off except the one at the current position (15 steps) and, with the note in tune, all off; the indicator over the display and the footswitch rings, red if far off and green within ±3 cents; in the editor, some 24 readings a second | Seen on the pedal and in the editor |
| Lights to choose | Done | the editor's “Lights” section: 10 animations for the knob LEDs (of a fixed colour: they only go on or off) and which knobs take part; 8 modes for the rings, brightness on and off, and a colour of its own for each footswitch; the same in every preset, they save themselves. With a knob animation the green indicator over the display lights too | The knob LEDs, seen lit on the pedal |
| Display and knob LEDs | Partial | a 29-bit register, read from the factory firmware; the tuner and the preset number; the knob LEDs, off outside the tuner unless something else is chosen in “Lights”. The data is inverted (low level = lit) | Seen with the tuner |
| Virtual tuning (pitch at the start) | Done | the pitch shifter in the first position, always in high quality and careful with the lows (bass) | Not heard |
| MASTER knob for the volume | Done | knob 1 | Tried |
| Knobs 2 to 15 with a function to choose | Done | in the editor, per preset: a block's setting, its switch or a path's level; they take the value over when turned, not when the preset loads; unassigned they do nothing | Not tried |
| Backlight as a level meter | Missing | (the knob LEDs and the rings can follow the output level) | — |
| Preset number on the display | Done | one digit: presets 1..9 and A b C d E F (10..15); a dash without a preset | Not seen |
| Changing preset without gaps | Partial | the chain fades and its memory is cleared a little at a time; a preset with another NAM capture takes a while to read it | Measured: no late audio blocks |

## 7. Connections

| Feature | Status | How we have it | On the pedal |
|---|---|---|---|
| USB MIDI for the editor | Done | NRPN, channel 16 ([EDITOR.md](EDITOR.md)) | Works |
| Changing presets from a DAW or MIDI controller (Program Change) | Missing | easy: Program Change → load preset | — |
| MIDI over Bluetooth | Done | the standard BLE-MIDI service with an open stack (`bt/ble`, from Optimist, and felucca-bsp's radio), `runtime/gx_ble.c`; for now it only carries the editor's messages; no password; some 30 KB of flash and 8 KiB of the blocks' pool | Works (22 Dec); it starts after cutting the power, 10 minutes without failures |
| USB audio interface (processed, processed + dry) | Missing | GalaxiaSDK's runtime has USB audio; it has to be enabled and the modes chosen | — |
| Music over Bluetooth | Missing | | — |

## 8. Editor

| Feature | Status | How we have it | On the pedal |
|---|---|---|---|
| Editor on the computer | Done | a web page (Chrome/Chromium), published or served on localhost; Linux, Windows and macOS | Works |
| Desktop application | Done | `desktop/` (Electron) for Linux, Windows and macOS: the same editor, it connects and reconnects by itself | Connects to the real pedal on Linux; not tried on Windows or macOS |
| Interface in sections | Done | Chain, Presets, Captures, Cabinets, Footswitches, Knobs, Lights, Tuner and System; a fixed list with the 14 blocks, to add with a click or by dragging | Tried with a simulated pedal |
| CPU and memory meters | Done | per block, the memory pool, the second core | Works |
| Languages: English and Spanish | Done | a selector at the bottom right; also in the application's menu; ready to add more | Tried with a simulated pedal |
| Editor on a phone over Bluetooth | Done | the same page, fitted to small screens; on iPhone, with the free app Bluefy and the page at an `https://` address ([EDITOR.md](EDITOR.md#bluetooth)) | Works (22 Dec) |
| Exporting / importing presets and banks to files | Done | one or all of them in a `.tankg.json`, with the NAM captures and cabinets they use inside; when importing you choose the slot, what the pedal already has is not repeated, and what is sounding does not change | Tried on the computer between two simulated pedals with the firmware's code |
| Loading several `.nam` / `.wav` by dragging | Partial | one `.nam` at a time; several `.wav` at once, by choosing them | — |

## What could come next

1. Program Change over MIDI: little work and very useful.
2. More distortion pedals with oversampling (Klon, RAT).
