# Step 17: hardware-wait stress tests, fewer games stuck on a black screen

Status: plan only. Waiting for "Yes, do step 17".

## Why

A game often stops and waits for a piece of hardware to say "done": the
VDP1 finishing its drawing, an SCU DMA or the SCU DSP ending, the SMPC
answering, the CD block raising a flag, the sound CPU replying. If our
machine never raises that flag, or raises it in a way the real one never
does, the game waits forever and the screen stays black.

Serge's Virtua Racing shows exactly this: NO PICTURE, the master CPU
stuck in one place. That is a commercial disc, so we never open it, run
it, trace it or read its report. Instead this step writes our own free
test programs that wait on every piece of hardware in the ways games do,
finds every wait our machine gets wrong, and fixes each one for every
program. Nothing is written for one game.

Rules, as in every step: the recompiler and runtime stay generic;
accuracy first (every existing picture, sound and state check must stay
the same unless a fix makes it more correct, and then I say which and
why); each new check proven by a deliberate break in a scratch copy;
long runs started detached; commit only on "Commit step 17".

What is "correct" comes from Sega's hardware manuals (SCU, VDP1, VDP2,
SMPC, SCSP, CD block and the SH-2 hardware manual), with open-source
emulators' notes only where the manuals are silent, and I name the source
for each rule in the code.

## Part A: the report says what a game waits on

Today the NO PICTURE note says where a CPU spins. It will also say
**what it is waiting on** when the loop reads a hardware register, in
plain words, for example "master waits for the CD block's DRDY flag" or
"master waits for VDP1 to finish drawing". Each kind is checked with a
small program of ours that waits on it on purpose.

This lets Serge read one line off his own screen and tell me, if he
wants, the same way he told me the FPS in step 15. I still never open
the game, its report file or anything from the disc.

## Part B: the wait programs

All in `tests/waits/`, our own SH-2 (and 68000) assembly, each a disc
made by `mkdisc`. Each program waits on one thing in several common
styles (polling a flag, waiting for the interrupt, both CPUs waiting,
waiting with a time limit) and shows a green or red square per test, so a
failure is visible in the picture, not only in the log.

| #  | Program | What it waits on |
|----|---------|------------------|
| W1 | **VDP1** | Draw end flag after a plot start, automatic drawing each frame, manual erase and frame change, the draw-end interrupt, a command list too long for one frame |
| W2 | **VDP2** | V-blank and H-blank status bits, the H/V counter latch, odd/even field in interlace, PAL/NTSC bit, waiting for a given line |
| W3 | **SCU DMA** | Busy bits for each level, the end interrupts, DMA started by V-blank or timer, two levels at once, indirect lists, the illegal-DMA interrupt |
| W4 | **SCU DSP** | Run a program, wait for its end flag and end interrupt, step mode, read results back, DSP DMA |
| W5 | **SMPC** | The busy flag for every command, INTBACK with continue and break, starting and stopping the slave CPU, clock change to 352 (which resets the slave), sound CPU on/off, reset enable/disable, set time |
| W6 | **CD block** | Every flag in HIRQ, the periodic status, disc change, the disc check commands, the MPEG card queries (answering correctly "no MPEG card" instead of not at all), file reads waiting for sectors, buffer full |
| W7 | **Sound** | The SH-2 and the 68000 talking through sound RAM, SCSP timers A/B/C and their interrupts, the 68000 started and stopped, the SCSP's interrupt to the SH-2 |
| W8 | **SH-2 on-chip** | DMA end flags, the divide unit (reading before and after it finishes), FRT compare and capture, the watchdog interval timer, the second CPU woken through the FRT |
| W9 | **BIOS** | The seven BIOS calls still "not provided", the values games read from the BIOS work area (clock speed, disc check result and the like), calls made from the slave |
| W10 | **Start-up order** | A game's typical first second: slave started, sound driver loaded, CD checked, VDP1 and VDP2 set up, all with waits between, in several orders |

Every program runs in both the interpreter and the recompiled app; each
is a check in `scripts/check.sh` that must reach "all green" within a
set number of frames (stuck = a real FAIL line) and match a reference
picture.

## Part C: find and fix

Run every program, list each test that stays red or hangs, and fix the
hardware in the runtime so it behaves as the manuals say. I post a short
table of what was wrong before fixing. Likely suspects before measuring:
the CD block's MPEG commands (not answered at all today), the seven
missing BIOS calls, SMPC clock change, and the order flags are raised in
relative to their interrupts.

## Tests and breaks

- Every wait program as a check (all green, in time, picture matches),
  interpreter and recompiled.
- The new "waiting on" line: one unit check per kind.
- Every existing check still passes.
- Deliberate breaks, each caught by a real FAIL: never raise VDP1's draw
  end, raise a DMA end flag before the DMA finishes, drop an MPEG answer,
  leave SMPC busy forever, never wake the slave, lose a sound RAM reply,
  give the wrong "waiting on" name, and one per fix made in Part C.

## What Serge does at the end

Nothing during the step. At the end, if he likes: rebuild his apps from
the launcher and tell me whether the NO PICTURE note still shows and the
one line it says. That is his own observation; I never run or read
anything from the disc.

## Not in this step

Speed work, timing accuracy (step 18), anything for one game, the MPEG
card itself (only the correct "not there" answer).

## Result (2026-12-07)

Ten wait programs (tests/waits/gen.py, 60 tests: VDP1, VDP2, SCU DMA,
SCU DSP, SMPC, CD block, sound, on-chip, BIOS, start-up). Each runs as a
disc test, interpreted and recompiled at Q=1, 16 and 200, and each test
leaves a result word that the check compares; the coloured bands on the
screen show the same results to a person.

| | before the fixes | after |
|---|---|---|
| wait tests passing | 50 of 60 | 60 of 60 |
| interpreted = recompiled | yes | yes |

What was wrong, and the fix (each follows the manuals, with Mednafen and
Yabause as a second opinion):

- CD block MPEG check with no card: E0 with CR2=1 now ends with MPED, E1
  with CR2=1 answers 0, and the MPEG commands 0x90-0xAF are refused with
  FF00/FFFF/FFFF/FFFF and MPCM. They no longer count as refused commands
  in the report. The report test cdcmd.s used 0x93 as its "unknown"
  command, so it now uses 0x0F.
- SCU DSTA (0x25FE007C) read 0 always; it now shows the DMA levels that
  are running and held up, and is read only.
- SMPC NMIREQ and CKCHG now give the master CPU an NMI (level 16,
  vector 11, mask set to 15, DMAOR NMIF). CKCHG also stops the slave and
  sound CPU and resets VDP1, VDP2, the SCU and the SCSP. The NMI pending
  flag lives in a spare ICR bit, so old save states still load.
- Four BIOS calls (0x210, 0x274, 0x29C, 0x2DC) now return instead of
  stopping as unsupported. A save state from an older build still holds
  the old pointers to them, so loading a state brings those four up to
  date (where they still hold the old value or 0). Still unsupported: 0x26C, 0x270, 0x288, 0x298,
  0x2CC.

The report: when the CPU is stuck in a loop that reads one place, the
short line says "WAITS ON <device> <flag>" (for example WAITS ON CD
MPST) or "WAITS ON RAM <address>", and the long text names the register
and its address. The report file now also has a "Short note:" line
with the words shown on screen. Five new report tests (wait_cd, wait_vdp1, wait_smpc,
wait_ram, wait_68k) check it.

Deliberate breaks are in scripts/breaks.sh under "step 17".
