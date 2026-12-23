# Step 18: accuracy tests, timing and edge cases

Status: first part done (measure, fix the timings below); not committed.
See "Result" at the end.

## Why

The machine now runs our test programs and the free homebrew, but many
of its timings are simplified: how long an instruction takes when it
reads slow memory, how long VDP1 takes to draw a sprite, exactly which
dot a register change lands on. Games that work by "do this much in a
frame" or "change the register on line 100" depend on those. This step
measures each one against the documented hardware and makes ours match.

Rules, as always: generic runtime, nothing for one game; test only with
our own programs and free homebrew; each new check proven by a
deliberate break; long runs detached; commit only on "Commit step 18".
Accuracy comes first, but every change is also timed with
`scripts/stress.sh` and the homebrew bench, and I report the cost.

## Where "correct" comes from

1. **Sega's hardware manuals** (SH-2, SCU, VDP1, VDP2, SMPC, SCSP), the
   numbers they give: cycle counts, wait states, line and dot positions.
2. **Free test suites written for real hardware**, if their licences let
   us run them: for example the Saturn 240p Test Suite and YabauseUT.
   We run them; we do not copy their code into the project.
3. **Optional, Serge's own Saturn.** Every test program in this step
   prints its measured numbers on screen. If Serge wants, he can run
   these discs (ours, free) on his real Saturn and
   send me a photo of the numbers; those then become the reference.
   Nothing depends on this: without it the manuals are the reference.

Where no source gives a number, I keep what we have and write it down as
"unknown" in this plan instead of guessing.

## The measuring programs

All in `tests/accuracy/`, our own assembly. Each uses a hardware counter
(the SH-2's FRT or the VDP2 H/V counters) as a stopwatch, does one thing
many times, and shows the measured number next to the expected one, green
or red.

| #  | Area | What is measured |
|----|------|------------------|
| A1 | **SH-2 instructions** | Cycles for every instruction kind, pipeline stalls (a load used by the next instruction, MAC and multiply back to back), branches and delay slots |
| A2 | **Memory speed** | Each area's wait states: high and low work RAM, VDP1/VDP2 memory and registers, sound RAM, CD block, A-bus; cache hit against miss; byte, word and long reads and writes |
| A3 | **Cache** | 4-way and 2-way modes, purge, cache-through addresses, one CPU seeing (or not seeing) the other's writes as real hardware does |
| A4 | **SH-2 edge cases** | Divide unit overflow and timing, DMA timing, FRT and watchdog counts, interrupt priority and the cycles before an interrupt is taken, illegal instruction in a delay slot, address errors |
| A5 | **VDP1 timing** | Cycles per command and per dot (normal, scaled, distorted, polygon, line), the effect of transparency, mesh and gouraud, erase time, when the frame buffers swap |
| A6 | **VDP1 edge cases** | Pre-clipping, end codes, high-speed shrink, double interlace drawing, 8-bit frame buffer, odd sizes and negative coordinates |
| A7 | **VDP2 timing** | Line and dot where V-blank and H-blank start and end in every resolution, NTSC and PAL; counter latch values; a register written mid-line takes effect on which dot or line |
| A8 | **VDP2 edge cases** | VRAM access cycle settings (what happens when a game sets them wrongly, as documented), special priority and colour calculation, shadow, sprite window, rotation edge cases, mosaic, reduction, line colour and back screen |
| A9 | **SCU** | DMA speed and how it slows the CPUs on the same bus, timer 0 and 1 at every resolution, DSP instruction corner cases, interrupt order when several arrive together |
| A10 | **Sound and SMPC** | 68000 instruction cycles, SCSP timer rates, envelope and LFO steps against the manual's tables, SMPC command durations and when INTBACK's interrupt arrives in the frame |

## How the work goes

1. Write the programs and run them all; post Serge a short table of
   what is off and by how much, before changing anything.
2. Fix the biggest differences first, in the runtime: wait states per
   memory area, SH-2 stalls, VDP1 draw time per command, then the rest.
   The recompiler gets the same cycle counts as the interpreter (it adds
   them per block), so both stay equal.
3. Existing reference pictures and sounds may change where they were
   based on a wrong timing. Each such change is listed in the result with
   the reason; none is accepted without one.

## Tests and breaks

- Every measuring program as a check: all green, interpreter and
  recompiled giving the same numbers.
- The 240p Test Suite and YabauseUT (if licences allow) as checks.
- Speed table before and after (stress programs and homebrew).
- Deliberate breaks, each caught by a real FAIL: one cycle off an
  instruction, a missing wait state, a wrong VDP1 cost, V-blank one line
  late, a register change on the wrong line, DMA not slowing the CPU,
  the interpreter and recompiler counting differently.

## What Serge does

Nothing is required. Optional: run our accuracy discs on his real
Saturn and send photos of the numbers.

## Not in this step

Speed work beyond keeping the cost reported, new features, anything for
one game. The 16-cycle turn between the CPUs stays unless the
measurements show it causes a wrong result; if so I ask first.

## Result (first part)

### The measuring programs

`tests/accuracy/gen.py` writes four programs (sh2, memory, vdp1, video:
80 measurements in all); `tests/harness/acctest.c` runs one and prints
each number next to the hardware range and its source
(`plans/18-sources.md`). In `scripts/check.sh` each is a disc run
interpreted and recompiled (equal at Q = 1, 16, 200) and must have every
measurement in range (`accuracy/NAME`).

Before the fixes 41 of 79 were in range; now all 80 are.

| What | Before | Now (hardware) |
|------|--------|----------------|
| Memory past the cache | free everywhere | high work RAM read 7, low 7/14, BIOS and backup 8/16, CD 16, SCU 8/4, sound 48, VDP1 28, VDP2 40; B-bus writes buffered (CPU 2, then 17 / 9 / 3 busy); line fill 7 + 3 |
| Division unit | instant | 39 cycles, overflow 6; an early read waits |
| Load used by the next instruction | free | 1 cycle (interpreter and recompiler) |
| TAS.B | 4 | 11 (it goes to memory) |
| VDP1 drawing | about 20% fast, MSB-on free | 16 a command, 8 (+4 pre-clipping) a line, 1 (6 read-modify-write, MSB-on too) a dot x 1.1875 (16-bit) / 1.09375 (8-bit), gouraud 4, colour table 16 |
| SMPC commands | all 1000 cycles | 92 SMPC clocks (SETSMEM 326, SETTIME 472, INTBACK status 1044, pads 380 + 804 a port) at 4 MHz, in the CPU clock of the mode |
| SCU DMA to sound RAM | 4 a long | 13 a 16-bit word |
| SCU V-blank OUT (interrupt, timer 0 reset; VDP1 frame change at its H-blank, plans/21) | line 0 | line 262 / 312, the last line (Mednafen); the TVSTAT bit still clears at line 0 |
| VCNT | the line number | jumps at vertical sync so the last line reads 0x1FF (Mednafen's table) |

Two expected ranges of the first table were mine and wrong, corrected
with the reason in gen.py: VCNT when the TVSTAT V-blank bit clears is 0
(Mednafen clears it with the new frame, not on line 262; the SCU signal
is what comes on line 262, now measured as `vcnt-at-vbout`), and HCNT
read after polling H-blank includes the polling reads' own time (a VDP2
read costs 40). TRAPA + RTE: 13 plus the two stack writes' bus time.

### Changed references and expected values (each with its reason)

- `tests/sound/ref/tone.wav`: the tone is sample-for-sample the same but
  starts 15 samples later (copying the 68000 program into sound RAM now
  waits for the B-bus); the key-off fade lands on the sound chip's own
  envelope clock, so its last steps differ slightly.
- `tests/stress/ref/everything.png`: the same scene a little behind in
  its animation (the program's work takes longer in machine time).
- `tests/sound/pollram.s`: fewer, slower polls of sound RAM (48 cycles a
  read), checked against the 68000's clock.
- `tests/sh2/trapa_rte.s`: 25 -> 27 cycles, two load-use pauses.
- Unit tests (SMPC, VDP1, VDP2, SCU): the new command, drawing, DMA and
  V-blank OUT times, each with the formula in a comment.

### Save states

The state format changed (version 2). States from steps 14-17 (version 1)
are upgraded on load: the new fields are inserted as zero (idle). Checked:
the step 15 state loads as the same machine in the old and new builds
(registers, cycles, memory, video line); `record/step15-state` now checks
that it runs on the same wherever it is loaded (the timing changed, so
not the same as 60 frames straight any more).

### Speed (1200 frames headless, unpaced; saturn-perf/step18)

| | before | after |
|--|--|--|
| stress level 2 (10 programs) | 170-709 fps | 176-706 fps, each within 3% |
| homebrew (7 discs) | 130-317 fps | 137-426 fps (faster: the machine waits on memory instead of running more code a frame) |

Homebrew pictures at frame 600: six identical, Sweeper the same intro
with its cursor a little further on.

## Result (second part)

### Instruction fetches

Every instruction (and every delay slot) now asks its CPU's chip for the
16-byte cache line (cache on, area 0) or the 4 bytes (otherwise) it sits
in, but only when that changes. A cache miss fills the line (7 + 3 in
high work RAM), cache-through code pays the area's read wait per 4 bytes
(7 in high work RAM), on-chip memory is free. Interpreter and recompiled
code do the same (`RC_IFETCH`); code run at a cache-through mirror of an
address has no recompiled code there and is interpreted (the programs
say how many such addresses they allow).

| Measurement | Before | Now | Hardware |
|------|--------|-----|----------|
| 64 NOPs, cache-through high work RAM | 64 | 302 | 275-307 (Mednafen) |
| 4096 NOPs through the cache, all misses | 4100 | 9222 | 8602-9830 (Mednafen) |
| 512 NOPs, in the cache | 554 | 554 | 486-563 (SH7604) |

### New measurements (fifth program, `sound`: 8 more, all in range)

| What | Now | Hardware |
|------|-----|----------|
| 68000: DBRA 10000 times | 238256 SH-2 cycles | 238084-238272 (68000 manual, 11.29 MHz) |
| SCSP timer B, prescale 1 / 2, from 0 | 155256 / 310696 | 255 counts (SCSP manual table 4.30) |
| Interrupt entry + handler (6) + RTE | +21 cycles | 19-35 (SH7604 13 + 6, Mednafen's memory) |
| The slave's cache after the master writes | old value | old value (no coherency); new after a purge |

`lines-320` / `lines-352` now time 100 lines instead of 10: an edge is
seen up to a poll turn late, and the cold cache at the start made 10
lines unreliable once fetches cost time. Ranges are +/- 100 cycles over
100 lines (one dot more or less a line would be 400).

### VDP1 and VDP2 edge cases (A6, A8)

Already covered by the picture and unit tests of steps 6-7 and 13:
clipping, end codes, 8-bit frame buffer, double interlace drawing
(DIE/DIL), priority, colour calculation, shadow, sprite window, rotation,
mosaic, reduction, line colour and back screen. New unit group
`vdp1-unit/edges`: negative coordinates, a sprite off the left edge with
an odd height, high-speed shrink with EOS 0 and 1. Pre-clipping only
changes the drawing time (in the VDP1 cost model since the first part).

Not done, a question for Serge: VDP2 VRAM access-cycle settings
(CYCA0-CYCB1). Mednafen (vdp2_render.c) hides the dots of a cell-mode
background whose pattern name or character data has no slot in its bank
and slows the CPU's VRAM access by the slots in use; we ignore the
settings. Modelling it would blank layers in every test program of ours
that leaves the registers at 0, and in homebrew made on emulators that
also ignore them.

### Changed references and expected values (each with its reason)

- `tests/sound/ref/tone.wav`: the same sound 24 samples later (the test
  starts from reset with the cache off, so copying the 68000 program
  now runs at the real speed of uncached code).
- `tests/sound/ref/mainplay.wav`: starts 1 sample later; the key-off,
  timed by the sound chip's own timer, lands one sample earlier after it.
- `tests/sound/pollram.s`: 2 polls each instead of 3, 0x7684 cycles
  (uncached code, as after a reset).
- `tests/stress/ref/everything.png`: the same scene, its animation a
  little behind at frame 12 (slower uncached code).
- `tests/disc/uint.s`: its made-up 400-cycle lines are now the real 1708
  (the BIOS's H-blank handler runs uncached and takes longer than 400).
- `lines-320` / `lines-352`: 100 lines (above).

### Save states

Version 3 (the fetch unit and size of each CPU, the fetch hook in the
bus tables). Versions 1 and 2 are upgraded on load. New check
`record/step18a-state`: a state saved by the first part's build
(version 2) loads and runs on the same wherever it is loaded.

### Breaks

New: fetches free, the 16-byte check used for 4-byte units, recompiled
code without fetches, version 2 states not upgraded, DBRA 2 cycles fast,
interrupt entry 6 instead of 13, CCR purge ignored. Eight older breaks no
longer matched the code (changed in steps 14-18) and were brought up to
date, among them the state version check. All 15 run: 15 caught, 0
missed, 0 stale (saturn-breaks/breaks18b.log); every break in the file
still applies to today's code.

### Start-up cache

(Changed in plans/21: the cache is on.) Our BIOS starts a disc with the cache off (as after a reset); no source
says what the real BIOS leaves. All seven homebrew discs turn it on in
their first frame, so it does not change them.

### Speed (1200 frames headless, unpaced; saturn-perf/step18)

The fetch check before every instruction costs host time.

| | first part | second part |
|--|--|--|
| homebrew (7 discs, same session) | 130-419 fps | 121-397 fps (4-9% slower) |
| stress level 2 (10 programs; first part from its own run) | 176-706 fps | 164-650 fps (3-13% slower; sound 15% faster) |

Everything stays well above 60.

### Not done

- VDP2 VRAM access cycles (question above).
- The slave's slightly slower bus; the A-bus cartridge's wait (no
  source); CKCHG waiting for V-blank edges. (Pad data waiting for
  V-blank OUT: done in step 23.)
- The 240p Test Suite / YabauseUT: both GPL-2, usable, but neither has a
  ready Saturn image; building them needs an SH-2 cross compiler (not
  installed; needs Serge's OK).
- Numbers drawn on screen for a real-Saturn run (optional; not made).
