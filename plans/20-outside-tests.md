# Step 20: test against other people's programs

Status: done 2026-12-19. Started 2026-12-18 ("Yes, do step 20"). See
"Result" at the end. Open: the `--vram-timing` default and real full
screen speed.

## Why

Nearly all our accuracy checks are programs we wrote ourselves. If we
misread the hardware, the test and the machine are wrong in the same way
and the check passes. Programs written by others, and tried by them on a
real Saturn, do not share our mistakes.

## Parts

1. **SH-2 cross compiler.** GCC 14.3.0 and binutils 2.44, built from
   source into `~/Desktop/CLAUDE/saturn-tools` (outside the repo, nothing
   in system folders). The script is `saturn-tools/build-toolchain.sh`.
   It is only needed to build the suites, never to build or check the
   recompiler.
2. **The suites.** YabauseUT (GPL-2, with the Iapetus library, GPL-2):
   automatic tests of the SCU, its DSP, both SH-2s, SMPC, VDP1, VDP2, SCSP,
   68000 and CD block. The 240p Test Suite (GPL-2, with libyaul, MIT):
   test pictures, scrolling, sound sync. Their code is not copied into
   this repo.
3. **Run them and list what is wrong**, before changing anything.
4. **Fix the runtime**, generic as always. A difference is fixed when the
   hardware manuals or a second source agree with the suite; a suite can be
   wrong too, and then the reason is written down here. Each fix gets a
   small test program of our own, so `check.sh` works without the suites.
5. **VDP2 VRAM access cycles (CYCA0-CYCB1) as a switch, off by default.**
   Pictures of the homebrew with it on and off, for Serge to decide.
6. **Small gaps.** `window/crisp` must notice blurry FILL scaling; real
   full screen speed measured; the occasional 60 fps runs in a 2560x1440
   window explained.

## Checks and breaks

- `check.sh` stays green and gets a check for each fix.
- Each new check is proven by a deliberate break (`scripts/breaks.sh`).
- Speed before and after on the homebrew discs.

## Not in this step

New features, speed work, commercial discs, a Sega BIOS, MPEG commands
(no MPEG card), the A-bus cartridges. No commit until Serge says so.

## Result

### YabauseUT: 73 of 105 tests passed before, 92 now

Built with `saturn-tools/build-yabauseut.sh`, run with
`saturn-tools/work/run/yutrun`. One group (SCU DSP DMA) used to hang; it
now finishes. What was wrong, and is fixed for every program:

| Part | What was wrong |
|------|----------------|
| SMPC (pads, clock) | a command written while one ran was lost; it now waits its turn. V-blank ends a pad read that was not collected |
| SH-2 division unit | the results of an overflow, the two copies of the result, and 0x80000000 / -1 |
| SH-2 timer, watchdog and DMA flags | cleared although the program had not read them |
| Second SH-2 | never got its V-blank and H-blank interrupts; the BIOS calls that set its vectors (number 0x100 + n) changed the first CPU's |
| SCU DSP | ran to its end at once; it now runs along with the CPUs. Pause, single step, its DMA's steps and loading its own program by DMA |
| SCU DMA | reading the B-bus with a step of 0; B-bus steps into work RAM |
| CD block | the data flag while seeking, filter numbers in four answers, filter mode kept whole, reading a directory like a file |
| Colour RAM | byte writes were dropped |

The 13 that still fail, and why they are left:

- **A-bus transfers (6)**: need a RAM cartridge, which we do not have.
- **SCU DMA C to B (1)**: only lengths of 4n + 1, where the real machine
  leaves a stray byte after the data. Not modelled.
- **Slave H-blank and V-blank (2)**: count how often an interrupt handler
  runs in a given time, which depends on how the authors' compiler built
  the handler. Ours is built by another version.
- **DSP timing (1)** (passes since step 21: the cache was off): wants one exact count that does not fit the manual's
  2 cycles an instruction. No second source.
- **Pad interrupt (1)**: marked unfinished by its author.
- **Open tray (1)**: wants BUSY right after the command. No second source.
- **File system scope (1)**: expects the files of the authors' own disc.

The VDP1/VDP2 groups (9, 10) give pictures to look at, not a verdict;
they look right, but nobody compared them with a real Saturn. Groups 13,
14 and 16-21 report nothing with our automatic build.

### 240p Test Suite

Before: a black screen, waiting for the SMPC for ever. Now it starts, and
the 58 pictures taken of its menus and tests look right, with these
exceptions:

- drop shadow and striped sprite show scrambled tiles in the empty parts
  of one layer: the suite leaves them without video memory time, so a real
  Saturn shows nothing there. Right with `--vram-timing` (below);
- vertical scroll shows stripes: the suite, as we built it, sets 16
  colours for a 256-colour picture;
- its 480p modes need a 31 kHz monitor mode, which we do not have.

### Video memory timing (`--vram-timing`), off by default

A layer may read its map or its dots only from a memory bank where the
program gave it time (CYCA0-CYCB1, RAMCTL); what it cannot read is 0. How
many slots a layer would need is not checked. It only changes the picture,
never the machine, so save states do not depend on it.

Compared on and off: all seven homebrew discs, 7 pictures each, 49 in
all, are the same dot for dot. Of the 58 suite pictures three differ, and
those three are better with it on. So nothing we may test with is hurt,
and little would be gained. It stays off until Serge decides.

### Speed

1200 frames without a window, recompiled apps, best of two runs, FPS:

| | step 19 | step 20 |
|--|--|--|
| Sweeper Squad | 133 | 130 |
| Disasteroids | 164 | 163 |
| Save Game Copier | 198 | 190 |
| Pong | 204 | 200 |
| Twelve Snakes | 219 | 212 |
| Flicky's Flock | 192 | 188 |
| 480P Mode Demo | 441 | 441 |

**Real full screen, measured 2026-12-22** (Sweeper Squad, built from the
code of step 24, 2560x1440, the size of the picture checked in every run):

| Full screen | fps |
|---|---|
| as played: no filter, CRT, and both with `--polygons 4` | steady 60 |
| unpaced, no filter | 120 |
| unpaced, scanlines | 118-119 |
| unpaced, CRT | 118-119 |

The first second is slower, while the window goes full screen. This is one
light game, about 20 seconds a run as played; heavy discs were not tried in
full screen. Use `saturn-tools/fullscreen-speed2.sh DIR` (DIR holds
`Sweeper.app`): the older `fullscreen-speed.sh` counts the launch time, and
two of its four full screen runs stayed small windows (cause not looked
into). Results: `saturn-tools/results/fullscreen.txt`.

**Heavier games, measured 2026-12-23** (built with the launcher's settings,
2560x1440, scripted buttons, play part only; two rounds agreed):

| Game | 4x + CRT, as played | the same, recording | 4x + CRT, unpaced | 1x, no filter, unpaced |
|---|---|---|---|---|
| Virtua Fighter 2 (fight) | 60 | 47-50 | 68 | 75 |
| Virtual On (fight) | 55-61 | 42-45 | 59 | 61 |
| Albert Odyssey (opening battle) | 37-50, mostly 38 | 37-50, mostly 38 | 45 | 61 |

Unpaced figures are averages. Virtual On ran almost wholly in the
interpreter (INT 99-100%): the code it plays with is not the code that was
recompiled. Virtua Fighter 2 was at 45-48%, Albert Odyssey about 30%. In
Albert Odyssey the cost is mostly the 4x polygons (up to frame 9600: 2.4
times the processor cycles of 1x). Other programs were open on the Mac.
Script: `saturn-tools/fullscreen-heavy.sh`.

Found on the way, fixed on 2026-12-23 (plan 5): SYS_CHGSYSCK did not change
the clock. Virtual On and Virtua Fighter 2 call it with 1; 1800 frames then
gave 31.9 and 32.0 s of sound, not 30 (Albert Odyssey, which does not call
it: 30.1).

The 60 fps runs of step 19 are still not explained: the display is 2560x1440 points, so that window covered
all of it, and macOS may then hand the picture straight to the display at
its 60 Hz. With the screen asleep they did not come back (12 runs, 112 or
140 fps). With it on, `fullscreen-speed.sh` gave 64 to 108 fps, launch
time included, so that settles nothing.

### Other

- `window/crisp` now notices blurry scaling.
- Save states of steps 14-19 load (version 4 of the format). New check
  with a real step 19 state.
- All breaks in the changed chip files (SCU, SMPC, CD block, VDP2
  picture, SH-2 on-chip) were run again. Two old ones were no
  longer caught: since step 14 they changed only the code for the
  repeated character around a rotation screen, not the main path. They
  now aim at the main path, and a new check (`vdp2-unit/over-character`)
  with two breaks covers the other.
- Four of our own test programs relied on what was wrong (two cleared
  flags without reading them, two copied into work RAM with the B-bus
  step); they are corrected.
