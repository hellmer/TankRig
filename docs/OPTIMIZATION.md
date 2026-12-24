# CPU and memory rules for the effect blocks

The project's rule (20 Dec 2026): **every block, present and new, is optimised to the utmost in CPU and
memory without taking away sound quality.** An optimisation is accepted only if the output is identical (or
differs only in floating-point rounding, below −80 dB) when compared on the computer with the previous
version, with the same input.

## The chip

- pi32v2 at 360 MHz: some 8,100 cycles per sample at 44.1 kHz for the whole chain.
- Floats live in the 16 general registers and there is no fused multiply-add. A loop that needs more than
  some 13 live values spills to the stack: look at it in the assembly
  (`clang -target pi32v2 -mcpu=r3 -mfprev1 -O2 -S`), count instructions per multiplication and search for `Folded Spill`.
- 452 KiB of RAM for everything (`.data` + `.bss`). The editor shows how much is left.
- Floating point only in the audio interrupt. The main loop does not save the FPU's state, so there only
  integers, for moving weights too (as 32-bit words).

## What we do

- **A block that is off costs nothing**: NAM does not run; the pitch only keeps its line up to date; the delay, when its
  repeats have not been heard for a whole line, clears it and stops running; the reverb, once its
  fade is over, stops running and clears itself on coming back.
- **Mono while possible**: up to the reverb the two outputs are the same, so the overdrive, the delay, NAM and the
  pitch work on a single side and copy it.
- **Just enough memory**: histories of the exact size (NAM: lookback + 64 columns per layer, in 32-sample
  sub-blocks), no reception copies and a single set of NAM weights (they arrive already in place; while a new
  capture arrives the NAM block goes silent, and starts with a fade as always), delay lines the size of the furthest
  read (pitch: 4096 samples). The resampler's filters keep only half a table: phase PH − p is phase p
  reversed.
- **Resampling with exact phases and in integers** (21 Dec): 160/147 gives 160 phases going up and 147 going down, each with
  its own taps (16 bits), instead of computing two neighbouring phases and interpolating: half the taps per sample, each with
  a 64-bit multiply-accumulate. The same response and the same residue (`tests/resample_test.c`). On the
  pedal, NAM at 48 kHz with two cores: 72 % → 63 % of total load. With its loops in assembly (the compiler
  spent three times as much per tap) and what follows, 53 %.
- **NAM: equal pieces and the head in integers** (21 Dec): at 48 kHz a block is 139 samples; in four pieces of 32 and
  one of 11, one core finished the short one and waited for the other, so now there are five of 28. The head (16 taps) has
  its weights in 27 bits and 64-bit sums, two samples at a time. The two halves cost almost the same (39 % and 38 % of a
  block at 44.1 kHz), so going lower asks for cheaper layers in both.
- **NAM in integers** (21 Dec): measured instruction by instruction on the pedal (360 MHz), a float sum or product
  costs 2 cycles; a 64-bit multiply-accumulate, 2; an instruction with two 16-bit multiply-accumulates, 1; reading a
  word, 2. That is why the convolutions are in 16 bits (one weight by two samples in each instruction, with the
  rounding error added to the next sample) and the activation, the mix and the 1x1 in 32 bits with 64-bit products. The
  loops are in assembly (`tools/gen_nam_conv.py` generates `fx_nam_conv.h`) and `fx_nam.c` carries the same sums in
  C, equal bit for bit. The scales adjust themselves per layer. `nam_process` with one core: 174 % → 81 %. What rules
  now are the memory reads.
- **Histories without a wrap**: each ring repeats its first 32 columns at the end, so no read of a
  sub-block wraps round and the loops need not be split (it saved some 1300 cycles per sample).
- **A first attempt in fixed point was slower** (commit 42660c4, reverted): Q23 signals and everything with 64-bit
  products, without the 16-bit ones (278 % with one core).
- **Memory according to the chain**: the large buffers (delay, reverb, NAM's history with its resampling, the pitch's line)
  are in a shared pool (`pool` in fx_chain.c) and only a block in the chain takes them. A new
  block asks for its memory with an `X_attach(mem)` and declares its size; `fx_init` checks that it adds up.
- **Reverb in 16 bits** (2026-12-21): its lines and the predelay keep 16 rounded bits (114 → 62 KiB). Against
  the float lines the difference stays 70 dB below the reverb, the tails last the same and end in silence
  (test on the computer). It costs CPU: on the pedal 115 ‰ in float and between 125 and 165 ‰ in 16 bits depending on
  how the code falls in the flash's cache (the conversion and the clipping are few instructions; what varies is the
  cache).
- **Reverb and fuzz by stages** (2026-12-22): before, each sample went through the whole block; now each stage works on 32
  samples in a row, its state fits in the registers and the lines' wraps are checked once per stretch. The reverb goes from
  some 700 to some 300 instructions per sample, works in the scale of its lines (without multiplying when going in and out of
  them) and only recomputes its coefficients if a control moves. The same output (`tests/reverb_test.c`; the fuzz, bit for
  bit). Measured on the pedal: reverb 163 → 79 ‰, fuzz 83 → 68 (Big
  Muff) and 67 → 61 ‰ (Fuzz Face). A chain of eight blocks with NAM at 48 kHz, from 864 on average and 1033 at the peak to 760 and 802.
- **Bluetooth**: every time a phone or computer nearby searched for devices, the radio's interrupt waited
  0.4 ms at the end of the packet and stopped the audio: peaks of 140 ‰ (measured: 620 ‰ at the peak with Bluetooth off, 720 to 886
  on). Now searches are attended to when the advertisement ends, without waiting (`ble_isr_max_us` in the
  console: some 12 µs, measured): the peak stays at 620 ‰ with a PC searching too. On connecting there is still one of 0.44 ms.
- **Measuring**: `tools/tg_cpu.py` gives the CPU of each preset and each block on the pedal, over USB, and leaves it as it was.
- **What is not touched**: the delay already stores 16 bits (GalaxiaSDK's decision, 90 dB of range); the 44.1↔48 kHz
  resampling keeps its 16 and 20 taps.

- **Four-knob blocks** (`fx_mfx.c`: GalaxiaSDK's lo-fi, as it is, and ours): off it is not computed,
  memory only in the chain, a single side in mono. On and with the mix fully up the dry signal is neither copied nor
  mixed: the lo-fi went from 29 to 14 ‰ on the pedal. (GalaxiaSDK's chorus, flanger, phaser, tremolo, tape echo, ping-pong and
  plate were removed on 2026-12-22.)
- **Noise gate and fuzz** (`fx_m_gate.c`, `fx_m_fuzz.c`, ours): in mono they compute a single side. Gate 14 ‰. The
  fuzz runs at 88.2 kHz (a 39-tap half-band, symmetrical: 10 products per sample each way) with first-order
  antialiased clipping (the average of the clipping between two samples, with its antiderivative): the aliasing of a
  2.5 kHz note with the fuzz fully up goes down from −25 to −38 dB (Big Muff) and from −26 to −47 dB (Fuzz Face). Big Muff 84 ‰, Fuzz Face
  68 ‰; without the antialiasing they would be 62 and 53. (The Big Muff's figures are those from before the next point.)
- **Big Muff, the circuit** (2026-12-22, `fx_m_fuzz.c`): each clipping stage is the equation of its feedback (470 pF and two
  diodes behind 1 µF), an implicit one. Instead of iterating, a table in flash (`tools/gen_fuzz_diode.py`, 512 straight segments, 6 KB) gives it
  solved with one read: the float's bits are the way in. The currents are divided by C/T, which saves a product per
  step. The output is the average between two samples (with the table's antiderivative): the aliasing below 16 kHz goes down by 10 to
  17 dB against not doing it. The tone control is a second-order filter that is only recomputed when the knob moves. Measured on
  the pedal, in silence: 115 ‰ (the previous one, 69).
- **Big Muff and oversampling, second pass** (2026-12-23): Big Muff 115 → 103 ‰ on the pedal. 20 % fewer instructions per sample. The average's
  division is only done on the edges: between close samples the midpoint is enough. The tables give the whole line (value and
  slope), without subtractions or going back from integer to float. The Big Muff goes up to 88.2 kHz with 6 taps instead of 39, because its
  first transistor has already removed the highs. The half-band's histories run in line, without wrapping. Its taps were tried
  two outputs at a time, sharing reads (65 instructions per sample), and one at a time (52, as they stay): on the pedal they cost
  the same, Fuzz Face 72 ‰ in both cases (before this pass, 65; cause not found). Counting instructions did not predict it. The same output bit for bit. Against the circuit, the Big Muff
  gives the same difference as before (0.1 dB) and the same aliasing (at most 0.3 dB worse where it is at −40 dB; 7 dB where it is at −80).
- **Tube Screamer** (`fx_m_ts.c`, 2026-12-22): the feedback (51 pF, two diodes and from 51 to 551 k depending on the drive) is also an implicit
  equation, and its curve changes with the knob. Instead of a table per position, a single one (`tools/gen_ts_diode.py`, 416 segments, 5 KB of
  flash): one diode at a time, all the curves are the same one, shifted. A single clipping at 88.2 kHz; the filters, at 44.1. The oversampling
  is the fuzz's, now in `fx_twice.h` (the fuzz gives the same output bit for bit). The mix's clean signal comes from a 19-sample
  delay, so it does not cancel with the effect. 1.3 KiB of the pool. Aliasing of a 2.5 kHz note with the drive fully up: −54 dB. Measured on
  the pedal, in silence: 73 ‰ (counting instructions, 55 had been estimated).
- **Equalizer and anti-resonance** (`fx_m_eq.c`, `fx_m_dereso.c`): the equalizer computes its coefficients only
  when a knob moves (17 ‰). The anti-resonance looks at the spectrum every four blocks, with the FFT spread over
  two blocks so as not to make a load peak, and a filter that does not cut is not computed. Its fixed cuts are only computed if they cut,
  and with the automatic depth at 0 the spectrum is not even looked at.
- **Compressor** (`fx_m_comp.c`): per sample it only looks for the peak (unsigned floats compare as integers) and applies the
  gain; the curve, in logarithms, runs every 8 samples, with the gain in a straight line from one to the next. The logarithm is not repeated if the
  peak does not change, nor the times if the knobs are still. 72 B of the pool, 48 B for its settings in the four scenes. Measured on the pedal, in silence: 9 ‰.
  Remaking at once a chain of eight blocks with fuzz at 48 kHz leaves 3 to 5 late blocks in six changes, the same with the gate in
  the compressor's place; with seven blocks, none.
- **Saturation** (`fx_m_sat.c`, 2026-12-23): the five kinds are a single loop with another table (`tools/gen_sat_curve.py`, 192 segments and 2.3 KB of flash
  each) and other constants: a first-order filter, the curve at 88.2 kHz (antialiased with its antiderivative) and the inverse filter.
  The table keeps half the slope: one multiplication less per sample than the Tube Screamer's. What changes when playing hard (the
  triode's bias, the pentode's sag) is computed every 32 samples. 1.7 KiB of the pool. Aliasing of a 2.5 kHz note with the drive fully
  up: −50 to −54 dB. Estimated with `tests/post_test.sh`, without the half-band: 233 to 244 cycles per sample (the Tube Screamer, 250). Measured on the
  pedal, in silence: 55 to 56 ‰ all five.
  The range that saturates is two state-variable filters (their coefficients can move) that are only computed if they are set;
  what is outside is the input minus the range, added with the same 19 samples of delay: with a weak signal, the sum is what it is without a range.
  Without a range, not one cycle more and the same bits; estimated, 43 cycles per sample with one limit and 78 with both (5 and 10 ‰). Measured on a Tank-B: 55 to 57 ‰ without
  a range, 65 with one limit and 68 with both.
  The tone is not in a biquad: with the coefficients moving it gave a one-sample peak at each step.
- **Second core** (NAM): a two-stage pipeline inside each audio block (layers 0..12 on core 1, 13..22
  and the head on 0, 32-sample pieces alternating two sets of buffers): the same arithmetic in the same order,
  the same output bit for bit. The last piece's second half goes to the next block: 4 steps per block instead of 5
  (one with only a first half and another with only a second), in exchange for 32 samples (0.73 ms) of delay. If core 1 fails halfway through a job, core 0 repeats it from the
  start (those layers' write pointers are put back: each layer rewrites the same columns).
- **Tuner**: the ISR only decimates by 2 to int16 in a 4 KiB ring; YIN runs in the main loop, in integers,
  every 40 ms and only with the tuner on. Long lags (below 345 Hz) are searched at a quarter of the
  rate and only the valleys are measured at the full one: some 6 times fewer operations, with the same error in `tests/tuner_test.c`.
  Below −30 dBFS, before searching, the signal of 20 ms before is subtracted: if almost nothing is left it is mains hum (50 Hz and its harmonics), not
  a note. It is one pass of 813 samples, less than two lags of the search, and with hum the whole search is saved.
- **Cabinet (IR)** (`fx_ir.c`): convolution in partitions of 128 samples, the audio block, so it adds no
  latency. The transform works on the in-between frequencies (the odd ones of a 512-point one), where 256 real samples
  are 128 independent complex values: the step that separates evens and odds is not needed, nor the special cases of DC and
  Nyquist, and the values stay in the order they come out, without reordering. The spectra are 32-bit integers
  with 64-bit sums (a multiply-accumulate costs half of what it does in float) and value by value over all the partitions: the sums
  do not leave the registers. In assembly (`tools/gen_ir_mac.py`), each multiply-accumulate runs in parallel with the next one's
  read. The CPU goes with the IR's length, and with the input in silence it computes nothing. The IR is stored in
  time (24 bits) and the audio transforms it on loading, one partition per block. 68 KiB. Error against
  direct convolution in double precision: the output's last bit (`tests/ir_test.c`). Measured on the pedal: 10.8 % CPU with 93 ms (a chain with NAM, 58.1 to 69.1 %
  on average and 64.1 to 75.0 % at the peak).
- **Changing preset or chain**: zeroing the new blocks' memory, computing the resampler's
  filters and starting NAM all fell in a single audio block, with the new chain on top, and it came late (a possible crackle).
  Now the memory is cleared over several blocks, a quarter of a block at a time and in silence (`lay_go` in
  `fx_chain.c`); the resampler's filters come already computed in the flash (`tools/gen_resample_taps.py`), which also
  lowers its residue (at 5 kHz, from −66 to −82 dB); and NAM spends a block in silence starting from zero before computing anything. A capture
  is read from the flash in 30 audio blocks instead of 118. `tests/switch_test.c`; on the pedal, `tools/tg_cpu.py changes`
  (six changes of each kind): from 44 to 33 late blocks. What was left, two for each start of NAM: at the beginning, each layer adjusts
  its scale by halving its ring several times, and it did so with the whole ring, almost all zeros. Now it only touches what has been written
  up to then (the same output bit for bit; in the worst test model, 142,000 samples become 28,000 in that block).
  With that, on the pedal: none late in two passes (peaks of 925 ‰; 2809 before), nor at start-up.
- **Scenes** (`fx_scene.c`): they are only values, 126 bytes each at first (190 now); the one sounding lives in `fx_p`, so
  the audio does not know they exist and they cost no CPU. Changing writes `fx_p` right after an audio block. As it moves
  many settings at once and very far, those that jumped now slide: NAM's input and output, the filters of the
  equalizer, the fuzz and the anti-resonance (interpolated coefficients, only in the block in which they change), the pitch's mix; the
  kind of fuzz and the reverb's size and predelay go through a fade. With the settings still, the same output as before
  and the same work. `tests/scene_test.c`. Measured on the pedal (`tools/tg_cpu.py changes`, two passes): switching six blocks on and off at
  once, none late and 879 ‰ at the peak; a preset's load, the same as before (588 and 591 ‰).
- **Pool**: 383 KiB (12 KiB go to the editor's view, 8 to Bluetooth and 1 to the hum remover), what the rest of the firmware leaves free. Blocks start
  aligned to 8 bytes. The eight-block chain that asks for most today takes 357 KiB.
- **Corners of RAM** (runtime/app.ld): `.bss.ram2` is what is left over of the window for code in RAM (16 KiB) and
  `.bss.ram3`, 11 KiB between the data that survives a restart and the loader's. They are zeroed at start-up,
  like `.bss`. There live NAM's weights, the tuner, the pitch's detector, the USB recording ring and the buffers
  of an audio block: 24 KiB more for the pool. The DMA ones have not been moved.
- **Pitch**: a line in 32-bit integers (2^24 = 1.0) with the first 16 samples repeated at the end,
  16-bit taps copied to RAM and the loop in assembly. When splicing, the two windows are copied together once
  and compared at 9 places. On the pedal, in thousandths of the block: 24 to 46 depending on the semitones
  (+12: 39), with peaks of 68 when splicing.

- **Memory freed** (2026-12-22): from 0.8 to 23.8 KiB free of main RAM and from 52 B to 1.3 KiB in `.bss.ram3`, without
  touching the audio or the presets' format.
  - The main loop's stack had 23.75 KiB and uses 1.1 at most (`tools/stack_use.py` adds up, in the binary, what each function takes
    along the deepest chain of calls): now 3.75 KiB. Should it overflow, the chip's protection restarts the pedal; `main_stack_free`, in
    the status line, says how much has never been used.
  - The editor's spectrum: the FFT of 1024 real samples is done as one of 512 complex ones. 4 KiB less and half the computing in the
    main loop; compared with the previous one over 297,000 values, 32 change by one step (0.75 dB) and the rest are the same.
  - Writing to the flash no longer copies each page: 256 B.
  - Measured on the pedal (in silence): the main stack used 1076 B at most (`main_stack_free` 2764); a preset with NAM, 594 → 601 ‰
    on average and 637 → 632 at the peak, the rise's cause not looked for; `tools/tg_cpu.py changes`, two passes, no late blocks and 918 ‰ at the peak (907 before).

- **Reading and computing at once** (2026-12-23): the pi32v2 starts two instructions together (“#”) if the first is a computation and the second a
  short read or write with registers r0..r7. The compiler hardly uses it (1,021 pairs in 41,800 instructions). `tools/pi32v2_pack.py` orders a
  stretch of code so that pairs come out, chooses the registers and runs it in a simulator. `tools/gen_nam_conv.py` (NAM and the resampling) and
  `tools/gen_fuzz_halfband.py` (the half-band of the fuzz and the Tube Screamer, `fx_twice.c`) use it; both have a `test` mode. The same output bit for bit,
  also compared on the pedal with the previous loops (`tools/lab`). Time of each loop: NAM's convolution 386 → 292 (6 taps) and 664 → 496
  (15), history 89 → 68, head 360 → 286, resampling 1004 → 855 and 1179 → 999, half-band 239 → 166. In thousandths of the block: NAM at 48 kHz
  481 → 384, at 44.1 kHz 402 → 317; Fuzz Face 72 → 64; Tube Screamer 73 → 68; Big Muff 103 → 101. Preset 1, from 589 / 630 (average / peak) to
  497 / 520; preset 2, from 806 / 866 to 702 / 754; eight blocks with NAM at 48 kHz, from 776 / 819 to 676 / 708. `tg_cpu.py changes`: none late.
  The pitch, untouched, read 43 in the first measurement and 55 in the following ones, with the previous firmware reinstalled too.
- **How long each thing takes** (`tools/lab`, cycles): reading a word from RAM 2, and two (`d[...]`) 4; from flash, if it is in the cache, 1; a double
  16-bit multiply-accumulate 1 (2 if the next one waits for its sum); a 64-bit one 2 (3 if it waits); float sum or product, `smax`, `umin` 2;
  `r += r * r (f)` 4, no advantage; everything else 1. A read paired with a float is free.
- **What did not work**: a second pass over NAM with fewer RAM reads and the order chosen by that count of cycles promised
  10 % less and cost 7 to 19 thousandths more (convolution 292 → 310). What rules is the number of pairs and lone instructions.
- **Reverb, Big Muff, Fuzz Face and Tube Screamer** (2026-12-23; the same output bit for bit on the computer):
  - `fx_twice.h` no longer copies: the block writes straight into the half-band's history, reads the odd samples from it and leaves
    its own in the next. The clippers do two samples per turn, without passing values from one register to another.
  - The reverb writes two lines per turn (they share the reads) and does four samples per turn in the other loops.
  - `held(x)`: a constant the compiler does not know. Otherwise it writes it again at each use (1.4 cycles); this way it keeps it in a register or
    on the stack, from where reading it next to a computation costs almost nothing. Only if it is in the stack's first 128 bytes: the large
    loops go in a function of their own (`ALONE`) and the working arrays in the state, not on the stack.
  - `tools/pi32v2_post.py` reorders what the compiler writes so that more pairs come out (the reverb and the Tube Screamer: 5 and 4 % less; in the fuzz
    it gained nothing and is not used). `APART` in a loop tells it that its pointers do not overlap.
  - `tests/post_test.sh` translates each block's assembly to C (`tools/pi32v2_to_c.py`), compares it bit for bit with the C and counts what it costs with the
    times from `tools/lab`. In cycles per sample, without the half-band: reverb 538 → 454, Big Muff 688 → 594, Fuzz Face 207 → 152, Tube Screamer
    330 → 250. Measured on the pedal, in thousandths of the block: reverb 80 → 62, Big Muff 101 → 90, Fuzz Face 63 → 54, Tube Screamer 68 → 55.
    Preset 2 (average / peak), 690 / 772 → 670 / 748; eight blocks with NAM at 48 kHz, 646 / 705 → 631 / 682. `tg_cpu.py changes`: none late
    in 96 changes, peak 968. With a strong hum at the input, which raises the anti-resonance (8 → 34): not to be compared with the earlier measurements.

## For a new block

1. Minimal state of the exact size; no “just in case” buffers. The large buffers, from the shared pool
   (`X_attach`), not static.
2. Coefficients once per audio block, with a ramp per sample; no `exp`/`sin` per sample.
3. If it is off, it does nothing (or the minimum to come back without noise).
4. Mono if the signal it gets is mono (`stereo` in `fx_chain.c`).
5. Look at the inner loop in assembly: no spills, instructions per operation noted in the comment.
6. Its CPU and memory appear in the editor (the protocol's block 6): measure it on the pedal. 3 meters are left unused and each
   block takes 2 (`stats_dirty` is 64 bits): one more block. Number 24 is the lights'.
7. Room in the preset: it can take 3840 B (15 pages, what its sector allows) and takes 936 (of 1024, four pages). Each new parameter is 2 B per scene, 8 in
   total, and as many of RAM; extra pages take RAM too (`page` in fx_store.c). Changing the format asks for a new number
   (`TGPE` is the last: after 9, letters), still reading the earlier ones, and its size in the editor's `PRESET_BYTES`.
8. If the main loop gets large new local arrays, `tools/stack_use.py`.
