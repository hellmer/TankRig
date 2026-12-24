# The effects chain's editor

`tools/editor/index.html` is a web page that talks to the `tankg_fx` firmware over USB MIDI (Web MIDI)
or over Bluetooth (Web Bluetooth, from a phone too: see [Bluetooth](#bluetooth)). It is at <https://hellmer.github.io/TankRig/>. With it you
build the chain (up to 8 of 14 blocks: noise gate, compressor, overdrive, Tube Screamer, saturation, fuzz, GalaxiaSDK's lo-fi, NAM, cabinet,
equalizer, anti-resonance, pitch shifter, delay and reverb), order it by dragging or with the arrows,
switch each block on and off, move its parameters, the master volume or the mute, use the tuner, turn on the
second core for NAM, keep presets, NAM captures and cabinets (IRs) in the pedal and set up the footswitches. What you do on the pedal
(footswitches A–D, the knobs) shows on the page at once. The idea of a control page in the browser is UltraRig's; the code is our own
(UltraRig's licence does not allow reusing theirs).

It serves the Tank-G and the Tank-B: the bottom line says which one it is connected to. With both plugged in at once it connects to
either of them, so leave only the one you want to edit. Presets exported from one can be imported into the other.

**Resonances**: with the Anti-resonance block after the amp or the cabinet, “Find resonances” listens to 6 s of what you
play (different notes, all over the neck) and marks up to four zones, from 500 Hz to 8 kHz, that always stand out, whatever the note. “Listen”
lets only that zone through and “Cut it” puts a fixed cut there. By hand: “Listen to a zone” and drag over the graph. The
cuts' points can be dragged too, and the wheel over one changes its width (Q). “Bring back brightness” raises the highs at the end, after the
cuts. The cuts are saved in the preset, and each scene has its own.
The “Automatic” button switches the automatic cuts off (it sets their depth to 0) and back on as they were; the fixed ones stay.

It is divided into sections: **Chain** (the list with all the blocks on the left; the chain and the chosen block's controls
on the right), **Presets**, **Captures** (the NAM models), **Cabinets** (the IRs), **Footswitches**, **Knobs**, **Lights**, **Tuner** and
**System** (volume, second core, hum remover and load). The preset in use, the volume and the mute are always at the top; the connection, the CPU
and the memory, at the bottom.

A click on a block in the list adds it at the end; drag it to put it somewhere in particular. Turn the knobs by dragging
up or down (with Shift, finer), with the keyboard's arrows or, once touched, with the wheel; double click, the initial value.

In **Footswitches**, each one has three lists (tap, double tap and long press) and, apart, the **Momentary** one: the block or
the mute that changes only while you hold it down. Choosing something there removes what the other three had.

The language is chosen at the bottom right: English or Spanish (the first time, the system's; if it is not Spanish, English). The
desktop app changes its menu too. To add another language: its table in `LANGS`, at the start of the script in
`tools/editor/index.html` (and the menu's in `MENU`, `desktop/main.js`); the test in `desktop/` says which texts it lacks.

What you do not save in a preset is lost at power-off (except the footswitches' configuration and the lights, which save themselves). At
power-up the last preset loaded or saved comes back.

## Scenes

A preset can have up to four scenes: four sets of switches and settings for the same chain. One press
changes several blocks at once (from verse to chorus, say) without changing preset: nothing is loaded, the delay's and the
reverb's tails carry on, and the settings move to their place without jumps.

- The **Scene** bar, above the chain, shows them. **Add scene** makes one, a copy of the one that is sounding, and goes to it;
  **Copy to…** puts the one that is sounding over another, and **Delete scene** deletes the one that is sounding.
- What you touch (on the page, with the footswitches or with the knobs) changes only the scene you are in, and is still there when you
  come back to it. **Same in all scenes**, in a block's panel, puts its values in all of them.
- Each scene keeps which blocks are on, all their settings and the two paths' levels and phase. Common to
  all: the chain, the NAM capture with its 48 kHz, the cabinet (IR), and the footswitches. Tap tempo changes the time in
  all of them, and using another capture sets its input and output in all of them.
- **Save** saves the preset with all its scenes. When it is loaded, scene 1 sounds.
- In **Footswitches**, “Change scene” offers going to scene 1, 2, 3 or 4, to the next or to the previous one (they wrap round). They belong
  to the preset, like the blocks' actions. The footswitch's ring has its scene's colour (1 green, 2 amber, 3 blue, 4
  magenta): bright if it is the one sounding, dim if not, off if the preset does not have it.
- The pedal's display shows the scene's number, with the dot lit, for a little over a second; then the preset's comes back.

The delay changes its time as when its knob is turned: sliding the pitch, like a tape.

**Going back to firmware without scenes, the compressor, the Tube Screamer, the saturation or its range**, presets saved with this one
are not seen (earlier ones are). This one reads them all.

## The pedal's knobs

In **Knobs** you choose what each knob from 2 to 15 moves: any setting of a block, its switch, or the levels and phase of the
parallel paths. Without a function they do nothing; 1 is always the master volume. When you turn a knob, its box is marked. In each
block's panel, the setting a knob moves carries its number (K2).

- The assignment goes with each preset: save it to keep it. It is the same in all its scenes.
- When a preset loads or the scene changes, the value is the saved one: the knob takes it over when you turn it (a little over 1 %), and it
  jumps to where the knob is. If you move that setting on the page, the knob lets go of it until you turn it again.
- What you move with a knob changes the scene in use, like what you touch on the page.
- NAM's 48 kHz setting cannot be assigned: it belongs to the capture.

## Presets as files

In **Presets**, **Export** saves a preset to a file and **Export all**, all of them to one. The file carries the presets
as they are stored in the pedal (not the unsaved changes) and, inside, the NAM captures and cabinets they use: it serves
as a backup and to take them to another pedal. Exporting and importing do not change what is sounding.

**Import…** opens a file and shows what it will do before writing anything: which slot each preset goes to (its original one if it is
empty, or the next free one; you can change it or leave it out), and its captures and cabinets. Those the pedal already has are not
repeated, even if they are in another slot or under another name; the rest go to free slots, never over another. If there are none left, it
says so, and the preset is imported without it. A stored preset is only replaced after you confirm it. With several presets, “Each
to its original slot” puts them all back in their place, to restore a backup.

A capture or a cabinet only goes in the file if its block is in the preset's chain. The footswitches that change
preset are the pedal's, as when loading any preset. On iPhone, the file is saved with the
**Save file** button, which opens the share menu.

The file (`.tankg.json`) is JSON: `format` (`tankg-fx-presets`), `version` (1), and the lists `presets` (`name`, original `slot`
from 1, `data`, and `capture` and `cabinet`: their place in the other two lists or `null`), `captures` and `cabinets` (`name` and
`data`). `data` is the flash's bytes (docs/TANKG.md) in base64, each with its CRC-32, which the editor and the pedal check.

## Two parallel paths

The chain can run in series or split into two paths, A and B, that are mixed afterwards; for example, the octave with fuzz on
one and a clean NAM on the other. **Split in parallel** sends the chosen block down path A and leaves B with the clean
signal. Share out the blocks by dragging them or with the **Before · A · B · After** buttons in their panel: those in “Before” and
“After” stay in series. Each path has its level (−47.5 to +12 dB; −6 dB from the start, so two equal paths add up to the same
as one) and B's phase can be inverted, in case the two cancel. Each block exists only once, so it is on
one path or on the other. Splitting costs only the mix and 3 KiB of the pool. Presets save it.

NAM and the fuzz answer a little late (up to 1.1 ms and 0.4 ms), and mixed with the other path they would cancel some frequencies: the
pedal delays the path that is ahead by just enough (`tests/parallel_test.c` measures the delays). The pitch is not matched: at
+12 it comes some 16 ms later, a delay that changes all the time, and it plays another note, so it does not cancel with the original.

## Bluetooth

The pedal advertises itself as “Tank-G” or “Tank-B”, whichever it is, with the standard MIDI service over Bluetooth LE, and carries the same
messages as USB. Tried on a pedal on 22 December 2026; loading NAM captures over Bluetooth has only been
tried with a simulated pedal.

- **iPhone or iPad**: Safari has no Web Bluetooth. Install [Bluefy](https://apps.apple.com/app/id1492822055) (free) and open
  <https://hellmer.github.io/TankRig/> in it; a copy opened as a file or from an `http://` address on the home network
  cannot use Bluetooth. Press **Connect** and choose “Tank-G” or “Tank-B”. There is no need to pair it in Settings first.
- **Your own copy**: any static hosting with `https://` will do; only `index.html` is needed.
- **Android and computer**: Chrome or Edge, if the device has Bluetooth. Press **Bluetooth**; there, **Connect** is for USB. The desktop app is still USB only.
- The page reconnects by itself if the connection drops. Loading a NAM capture is slower than over USB.
- **No password**: whoever is near and knows the page can connect, one at a time. In the console, `b` + Enter turns
  Bluetooth off or on until the next start.
- **USB and Bluetooth at once**: the pedal answers the last editor that sent something, and on changing sends it the whole
  state. The other one does not hear about the changes until it is used.

## Tuner

The **Tuner** section (or a footswitch with the “Tuner” action). While it is on the output is silent, the
pedal shows the note on its display, turns the footswitch rings and the indicator red if it is far off and green if it is in tune,
lights a single knob LED, the one at the current position, in its fixed colour (in tune, all off), and
sends the note's frequency every 40 ms; the page turns it into note and cents (A4 = 440 Hz). It detects from 30
Hz (the low B of a 5-string bass) to 1.4 kHz with YIN on the input at half the sample rate. On the
computer, with synthetic signals: ±0.2 cents of error from 31 to 660 Hz, −1.8 cents at 1320 Hz.

## GalaxiaSDK's effects

The lo-fi is that of GalaxiaSDK's `examples/multifx` (MPL-2.0, David Hilowitz), copied unchanged (`fx_m_lofi.c`) and
made into a block: its four knobs and a mix (the dry signal stays full up to halfway while the
effect comes in, then the dry goes down, as in GalaxiaSDK). Checked on the computer: with the block on, the output is
identical bit for bit to GalaxiaSDK's with the same knobs. What the block adds (`fx_mfx.c`), for CPU and
memory: off, it stops being computed as soon as it has faded; on and with the mix fully up only the
effect is computed; it takes memory only while it is in the chain; and it does not turn the signal into stereo, so what comes after it
still computes a single channel.

## Second core

The AC791N has two cores. With **Second core for NAM** (in System) the NAM block splits its work: the second
core computes the first half of the layers of a 32-sample piece while the first computes the second half
of the previous piece. The output is identical bit for bit (checked on the computer, also with a real thread acting as the
second core). Each audio block finishes the previous one's last piece, so the two cores work at once
all the time; in exchange, on two cores NAM runs 32 samples (0.73 ms) late (when going from one to two, NAM comes back
in from silence). On some units of this chip family the second core misreads the shared RAM
under load: the firmware watches it and, if it fails, retires it and carries on with one core until power-off (the meter says
“not available”). It comes switched on. Measured on a Tank-G v2: 10 minutes with NAM at 48 kHz without a single failure.

## NAM

The **Load a .nam file…** button, in the Captures section. It takes an A2 `.nam` (like TONE3000's: they carry A2 Lite and A2
Full inside, and the Lite, of 3 channels, is used) or a lone WaveNet with the A2 Lite shape. The page checks the shape (23 layers,
A2's kernels and dilations, 1871 weights) before sending it, and sets the output to leave the model at about −18 dBFS
according to its `loudness`, like the NAM plugin's normalisation.

The pedal runs at 44.1 kHz and captures are usually made at 48 kHz. Run as it is, a 48 kHz capture sounds with
its whole equalisation 8 % lower (almost a semitone and a half). With **Run at 48 kHz** (it comes on by itself if the `.nam`
says 48 kHz) the block resamples to 48 kHz, runs the model there and goes back to 44.1 kHz (`fx_resample.c`: windowed
sinc, flat up to 15 kHz, −0.3 dB at 15 kHz, residue below −50 dB, 0.4 ms of delay). On the pedal
it raises the total load by some 8 points (45 % → 53 %), so it asks for the second core: with one alone it does not fit.

The engine (`examples/tankg_fx/fx_nam.c`) is new C code that follows the shape and weight order of
NeuralAmpModelerCore's `a2_fast` (MIT). Checked on the computer against a reference implementation: maximum error 3·10⁻⁷.

## Cabinets (IR)

In the **Cabinets** section, **Load .wav files…** saves one or several speaker responses in the free slots (there are
8); “Load here” and “Replace” choose the slot. The last one loaded stays in use, and sounds if the
**Cabinet** block is in the chain and on. Each preset remembers its own. The block's normal place is after NAM (with
a capture of the amp alone, not one that already includes a cabinet) or after the fuzz, and before the reverb: it works in mono.

The page prepares each file: it takes the first channel (the left), removes the silence at the start, which would only be
delay, converts it to the pedal's sample rate, cuts it to 93 ms (4096 samples) with a fade if it is longer, and sets the
level so that the average between 100 Hz and 5 kHz is 0 dB: that way changing cabinet does not change the volume. PCM of 8, 16, 24
and 32 bits and floating point of 32 and 64, at any sample rate. Short ones take less CPU.

When installing firmware with `gx_flash.py`, the cabinets are kept if `gx_flash.py` is from this version or later; an
older one erases them (not the presets and captures).

## Pitch shifter

Made with low notes in mind, down to the B of a 5-string bass (31 Hz). A single read head sounds over a delay
line, and it only changes to another, in a 10 ms fade, when it runs out of line. The jump lands where the signal is most
like itself: there is no need to guess the note. It reads with a 16-tap filter.

On the computer (`tests/pitch_test.c` and test tones), what is left over in a single note stays between 50 and 75 dB
below, up to ±12 semitones. Fifths and fourths come out clean too, down to a bass's low E (41 Hz): the
jump reaches 55 ms, what they take to repeat. A chord of more notes never repeats exactly, and no splice
fixes it entirely.

When shifting up, each piece of sound is read more than once, and an attack read twice is heard double. The pedal detects
each attack, goes back before reaching it and no longer jumps over it. In very fast fifths one may slip through.
At +12, attacks come out some 16 ms later in single notes and some 20 ms in fifths.

## Desktop app

The same page, as an application for Linux, Windows and macOS (`desktop/`, Electron: it carries inside the Chromium
that Web MIDI needs). It connects by itself when opened and again if the pedal is unplugged or restarts.
**Disconnect** frees the pedal's MIDI port, to install firmware without closing the application; afterwards, **Connect**.

The packages are made by hand, each on its own system (below), and come out in `desktop/dist/`:

- **Linux** (x86-64): the `.AppImage`. Make it executable (`chmod +x`) and open it; nothing gets installed.
- **Windows** (x64): the `.exe` installer; from Linux you can make a `.zip` that is unzipped and opened without
  installing (`npx electron-builder --win zip`). It is not signed, so SmartScreen warns: “More info”, “Run anyway”.
  MIDI there usually belongs to one program at a time: close the web editor's tab or any other program using it.
- **macOS**: the `.dmg` (`arm64` for Apple silicon, `x64` for Intel). Not signed by Apple: the first time macOS
  blocks it; allow it in System Settings, Privacy & Security, “Open Anyway”.

To work on it (Node 22): `cd desktop`, `npm ci` and `npm start`, which opens `tools/editor/index.html` just as it is in
the repo. `npm test` tries it with a simulated pedal and `npm run dist` makes the package for the system you are on
(in `desktop/dist/`; macOS's only comes out on a Mac). The version number is in `desktop/package.json`.

## Looks

The looks are [TOTEMui](https://totem.iltim.as)'s (MIT), with its font, Departure Mono. The knobs, faders, switches and
meters are its Svelte components; the buttons, lists and panels are plain HTML in its style, in the page's CSS. Each
block keeps its colour, the same as its ring on the pedal.

`index.html` is still a single file that works without a network: the components go inside, between the marks `totem:css` and `totem:js`.
That part is not edited by hand. It comes from `tools/editor-ui/` (Node 22): `npm ci` and `npm run build`; `npm run check` says whether the
page carries the latest. The rest of the page is edited as always, without building anything. In its HTML they are written as `<tt-knob>`,
`<tt-fader>`, `<tt-switch>` and `<tt-meter>` (`tools/editor-ui/src/elements.svelte.js`). `tests/totem_editor_test.mjs` tries the controls.

## Opening it from the repository

The published page is <https://hellmer.github.io/TankRig/>, from the `gh-pages` branch, which `tools/publish_editor.sh` updates with
`tools/editor/index.html`.

To open the repository's own copy: Web MIDI only works in Chrome, Chromium or Edge, and from `localhost` or https. At the repo's root:

```
python3 -m http.server 8000 --bind 127.0.0.1 -d tools/editor
```

and open <http://localhost:8000/> in Chrome or Chromium. Press **Connect** and accept the MIDI permission. To install firmware, press **Disconnect** first or close the tab: the editor holds the pedal's MIDI port.

## Protocol

NRPN on MIDI channel 16 (status `0xBF`), both ways:

| CC | Value |
|---|---|
| 99 | block |
| 98 | parameter |
| 6 | value, 7 high bits |
| 38 | value, 7 low bits: applies the change |
| 119 | `1` (to the pedal): asks for the whole state. `2` (from the pedal): end of the state |
| 118 | (from the pedal) protocol version, now `4`, before the state |
| 20 | (to the pedal) a NAM model starts: the NAM block goes silent until the end; if the model is rejected it is left without one (the signal passes) |
| 21 | (to the pedal) 7 bits of the model: 1871 float32 words, each in 5 pieces, the low one first |
| 22 | (to the pedal) end of the model; the value is the sum of all the pieces modulo 128 |
| 23 | (from the pedal) `1` model loaded, `2` rejected, `3` the pedal is busy with the flash (try again) |
| 24 | (from the pedal) a directory entry starts: `0`..`14` preset 1..15, `64`..`79` NAM capture 1..16, `96`..`103` cabinet 1..8 |
| 25 | an ASCII character of a name: from the pedal, of the entry in progress; to the pedal, it is added to the name of the next save |
| 26 | (from the pedal) end of the entry: `1` taken, `0` empty |
| 27 | (from the pedal) result of a storage order: `1` done, `2` could not, `3` busy |
| 28 | (to the pedal) clears the name of the next save (16 characters at most) |
| 30 | (from the pedal) preset in use (`127`: none) |
| 31 | (from the pedal) NAM capture in use (`127`: none or not saved) |
| 32 | (from the editor) look at block `v` (any in the chain; firmware from before 2026-12-23 only looks at 17 to 22; `0`: none); repeated every second while the panel is open, and the pedal stops sending 3 s after last hearing it. (From the pedal) a view of that block starts; `v` = 84 (20 + 64): the anti-resonance's fine view, for detecting |
| 33 | (from the pedal) the view's 99 values, one after another: 48 bands from 30 Hz to 16 kHz before the block, 48 after it (equalizer and anti-resonance only; otherwise 0), input peak, output peak, input RMS; each value in steps of 0.75 dB from −96 dBFS. Some 15 views a second, of 1024 samples (23 ms) of the left side; the main loop does the analysis, the audio only copies. In the fine view, 96 bands from 200 Hz to 12 kHz before the block and the same three levels |
| 35 | (from the pedal) cabinet (IR) in use (`127`: none). Firmware without the Cabinet block does not send it, and the editor does not offer it |
| 36 | (to the pedal) an IR's upload to slot `v` (0..7) starts |
| 37 | (to the pedal) 7 bits of the 256-byte page in progress, the low ones first |
| 39 | (to the pedal) end of the page; the value is the sum of its pieces modulo 128. (From the pedal) `1` send the next page, `2` rejected, `3` busy, `4` saved |
| 40 | (from the pedal, after 118) `1`: it can hand over and take whole objects; without it, the editor does not offer exporting. (To the pedal) starts saving object `v` (its directory number, as in 24): like 36, with the same pages (37 and 39), but without changing what sounds |
| 41 | (to the pedal) the object to be read. (From the pedal) it is not there |
| 42 | (to the pedal) send page `v` of that object: the pedal answers with its 256 bytes in 37 messages. (From the pedal) end of the page; the value is the sum of its pieces modulo 128 |
| 43 | (to the pedal) the anti-resonance only lets zone `v` of its input be heard (1..127: from 100 Hz to 12 kHz, exponential; `0`: everything again); repeated every second, and 3 s after last hearing it the pedal stops. It is not saved in any preset |
| 34 | (from the pedal, over Bluetooth only, after 118) half of the largest BLE-MIDI packet the connection takes, so that the editor fills its own |

Version 4 of the protocol (3 had 5 positions and 5 blocks; block 0 changed its numbering). Block 7, write
only: orders for the pedal's storage, with the number (from 0) as the value. 0 load preset; 1 save preset
(chain, every block's parameters, the capture in use and the footswitches; not the volume, the mute, the tuner or the
second core); 2 delete preset; 3 use capture (with its input, output and 48 kHz); 4 delete capture; 5 slot where the
next capture uploaded will be saved (`127`: none); 6 use cabinet; 7 delete cabinet. To upload a capture the editor sends its output and 48 kHz,
the name (CC 28 and CC 25), the slot (7.5) and then the model (CC 20 to 22). An IR goes by pages, each when the pedal asks for it (CC 36, 37 and 39): first the header, then the samples
(docs/TANKG.md); after 5 s without a page, the pedal gives up. A preset is as many pages as its format takes (four now), a capture 30 and a cabinet the header and its samples: as they are in the flash. The pedal writes the first page last and only if the CRC-32 matches; until then the slot stays empty. The pedal sends the whole directory when asked
for the state, and each entry that changes.

Block 8, read and write: the footswitches (examples/tankg_fx/fx_switch.h). Parameters 0 to 11: footswitch × 3 + gesture
(0 tap, 1 double tap, 2 long press), A = 0..2, B = 3..5, C = 6..8, D = 9..11; 12 long press in ms
(300..2000); 13 double-tap window in ms (150..600). An action is `type << 7 | argument`: 0 nothing; 1
switch the block on/off (argument 1..5, 10 or 16..23); 2 momentary block; 3 mute; 4 momentary mute; 5 next
preset; 6 previous preset; 7 fixed preset (argument 0..14); 8 the delay's tap tempo; 9 tuner; 10 go to scene `argument` (0..3); 11 next scene; 12 previous scene. With the tuner on, pressing any footswitch only turns it off (without its action). Momentary ones only go on the tap and
leave that footswitch without a double tap or long press (the pedal clears them). Each preset saves the 12 actions
(since preset format 3). When it is loaded, each slot takes the preset's unless the
current one or the preset's is a preset change (5, 6, 7): those stay as they are in every preset. What there is
now, with the times, is also saved in flash 1.5 s after the last change (0x81000/0x82000, docs/TANKG.md).

Block 12: the knobs (examples/tankg_fx/fx_knob.h). Parameters 0 to 13: what knob 2 to 15 does, `block << 5 | parameter` with the numbers
of the table below; 0 nothing. The pedal rejects what does not go in the scenes (the chain, the capture and its 48 kHz, block 0). 14 (from
the pedal only): the knob just turned, 2..15, with or without a function. Earlier firmware does not send this block.

Block 24, read and write: the lights (examples/tankg_fx/fx_light.h), the same in every preset. 0 animation of the
knob LEDs (0 off, 1 steady, 2 running, 3 back and forth, 4 fill and empty, 5 blinking, 6 alternate, 7 random,
8 output level, 9 at the delay's tempo, 10 only those that do something); 1 its speed (0..100: one turn in 4 s to 0.3 s);
2 and 3 which knobs take part (bits of knobs 1 to 8 and 9 to 15); 4 animation of the rings (0 steady, 1 breathing, 2 wave from A
to D, 3 spin, 4 blinking, 5 output level, 6 at the delay's tempo, 7 rainbow); 5 its speed; 6 and 7 brightness of a footswitch
that is on and of one that is off (0..100; at 100, a quarter of what the LEDs give); 8 to 11 colour of footswitches A to D (0 that of its
function, or `4096 | red << 8 | green << 4 | blue`, 0 to 15 each). They are saved in flash 1.5 s after the last change.
With an animation on the knob LEDs, the indicator over the display also lights, steady and green: the
factory firmware does not light those LEDs without it. With the tuner on, its lights rule. The editor draws them with the same sums (`lightKnobs`, `lightRings`;
`tests/light_editor_test.mjs` compares them). Earlier firmware does not send this block.

Chain: putting in a position a block that is already in another swaps them; putting in a block that was not there replaces
the one in that position; 0 empties it. A block outside the chain takes neither CPU nor memory: the blocks share a
pool of RAM (383 KiB) and only those in the chain take up room. The pedal rejects a chain whose blocks do not
fit (the editor marks in the list those that do not). A block that comes in or changes place in the pool
starts in silence (no tails); reordering alone moves nothing. The editor first sends 0 to the positions of the
blocks that leave (so a chain that fits does not go through one that does not), puts the new ones in empty positions (over another they would
throw it out, with its tails) and then the whole chain from front to back. A
preset changes the 8 positions at once.

The pedal sends in the same format every parameter that changes (footswitches, knobs or a value it rejects, so that the
page shows the one that holds).

| Block | Parameters (0..1023 unless stated) |
|---|---|
| 0 general | 0 volume; 1 mute (0/1); 2 tuner (0/1, silences the output); 3 second core for NAM (0/1); 4 to 11 the block in position 1 to 8 of the chain (block number; 0 empty); 12 remove the hum in silence (0/1; 1 from the start; not in the presets, saved with the footswitches) |
| 9 parallel paths | 0 positions of path A (bit s: position s + 1) and 1 those of B; both 0, all in series. 2 level of A and 3 of B (0 nothing; 1..120: −47.5 to +12 dB in half dB); 4 invert B's phase (0/1). The signal splits at the first position of a path and is mixed after the last; in between, a position in neither (or both) goes through A; empty ones do not count. A path without blocks carries the signal as it is. Earlier firmware does not send this block, and the editor does not show the paths |
| 11 scenes | 0 the scene in use (0..3; writing it is going to it) and 1 how many there are (1..4, read only). Orders, write only: 2 add one, a copy of the one sounding, and go to it; 3 delete scene `v` (not the only one); 4 copy the one sounding over `v`; 5 make `block << 4 \| parameter` the same in all (parameter 15: the whole block). After changing scene the pedal sends the values that change; if it rejects an order, it sends 0 and 1 again. Firmware without scenes does not send this block, and the editor does not show them |
| 1 overdrive | 0 on (0/1); 1 drive; 2 tone (600 Hz–8 kHz); 3 level |
| 2 delay | 0 on; 1 time (40 ms–1.2 s); 2 repeats; 3 mix; 4 the repeats' tone (800 Hz–12 kHz) |
| 3 reverb | 0 on; 1 decay (0.3–12 s); 2 tone (1.5–12 kHz); 3 mix; 4 predelay (0–120 ms); 5 size (9 steps) |
| 4 NAM | 0 on; 1 input (−12 to +24 dB); 2 output (−30 to +12 dB); 3 there is a model (read only); 4 run at 48 kHz (0/1) |
| 5 pitch | 0 on; 1 semitones (0..48: −24 to +24); 2 cents (0..200: −100 to +100); 3 mix |
| 10 cabinet | 0 on; 1 level (−24 to +24 dB, 0 at 512) |
| 16 lo-fi | 0 on; 1 crush (44.1 kHz to 1.5 kHz); 2 bits (16 to 3); 3 tone; 4 drive; 5 mix |
| 17 noise gate | 0 on; 1 threshold (−80 to −30 dBFS); 2 release (20 ms–0.8 s); 3 how far it closes (10 to 90 dB); 5 mix. Best first in the chain |
| 18 fuzz | 0 on; 1 fuzz; 2 tone (Big Muff: lows to highs through the mid scoop; Fuzz Face: dark to bright); 3 volume; 4 kind (up to halfway Big Muff, from halfway Fuzz Face; the Big Muff is the NYC's circuit, and its three controls the pedal's: Sustain, Tone and Volume); 5 mix (at halfway the whole clean signal is in: the bass's lows) |
| 19 equalizer | 0 on; 1 lows: frequency (shelf, 30–500 Hz); 2 lows: gain; 3 bell 1: frequency (40 Hz–10 kHz); 4 its gain; 5 its width (Q 0.3–8); 6, 7, 8 bell 2, the same; 9 highs: frequency (shelf, 1–12 kHz); 10 highs: gain; 11 output level. Gains ±15 dB, 0 at halfway (512). No mix. In the editor, four points on the curve: dragging changes frequency and gain, the wheel a bell's width |
| 20 anti-resonance | 0 on; 1 sensitivity (a peak counts if it stands 12 to 3 dB above what is around it); 2 depth (maximum cut, 0 to 18 dB; 0: no automatic cuts); 3 from (300 Hz–4 kHz, up to 12 kHz); 4 recovery (1 s to 55 ms); 5 mix. Very sensitive and from low down it also touches the notes' harmonics. Fixed cuts, before the automatic ones: 6, 8, 10 and 12 frequency (100 Hz–12 kHz); 7, 9, 11 and 13 how much (0 to −24 dB); 14 to 17 the width of each (Q 1.5–16); 18 bring back brightness: a high shelf at 3 kHz, 0 to +12 dB, after all the cuts |
| 21 compressor | 0 on; 1 threshold (−50 to 0 dBFS, peak); 2 ratio (1.5:1 to 20:1); 3 attack (0.5–50 ms); 4 release (40 ms–1 s); 5 output level (−10 to +30 dB). No mix: to add the uncompressed signal, the parallel paths. Before the fuzz, the octave or NAM; after the noise gate, because the level raises the noise too |
| 22 Tube Screamer | 0 on; 1 drive; 2 tone; 3 level; 4 mix (at halfway the whole clean signal is in, delayed as much as the effect, so that adding them cancels no frequencies) |
| 23 saturation | 0 on; 1 drive (−6 to +30 dB); 2 tone (tilts around 700 Hz: ±6 dB, flat at halfway); 3 level (0 dB at 640); 4 mix (like the Tube Screamer's); 5 kind: 0 tape (the highs saturate first, slightly more lows), 1 triode (even harmonics; the harder you play the more asymmetric), 2 pentode (odd, firmer; it lets the attack through and gives), 3 transformer (the lows saturate), 4 transistor (clean almost to the end, then clips at once). More drive barely raises the volume. Changing kind fades 12 ms down and 12 up; 6 and 7 the range that saturates: from (high-pass, 0 no limit, 30 Hz to 5 kHz) and to (low-pass, 200 Hz to 16 kHz, 1023 no limit), 12 dB per octave. What is outside the range passes clean: neither the drive, nor the tone, nor the level touches it |

Block 6, read only and from the pedal to the editor every 0.5 s once the editor has asked for the state: the meters.
0 average CPU and 1 peak, in thousandths of an audio block's time; 2 RAM used and 3 total RAM, in KiB; 4 audio
blocks that came late since the start; 5 second core (0 off, 1 running, 2 retired: one core); 6
memory of the blocks' pool in use and 7 its size, in KiB; 8 + b the CPU of block b (1..16; b = 9, splitting and mixing the paths), in thousandths;
25 + b its memory, in KiB. And the tuner, as soon as it has a new reading: 42 and 43 the frequency in hundredths of
a hertz (14 high and low bits; 0: no note) and 44 a counter; the reading is complete when the counter arrives. 45: times the load protection switched blocks off (three audio blocks in a row above 90 % of their time: NAM first, all of them if it was not NAM), so that the main loop, USB and the watchdog stay alive; 46: `1` if the pedal started after a watchdog reset (it starts with NAM off even if the preset has it on). 47 and 48: the CPU of blocks 17 and 18; 49 and 50: their memory; 51 and 52: the CPU of blocks 19 and 20; 53 and 54: their memory; 55: the memory of 21, and 56 its CPU; 57: the CPU of 22, and 58 its memory; 59: the CPU of 23, and 60 its memory.
