# Step 5: loading programs and the free BIOS replacement

Status: done, not committed (Serge gave the go-ahead for step 5 on 2026-12-03).

## Goal

Boot a program from a disc image the way a Saturn would, without any Sega
code: read the disc, check and load IP.BIN, load the first-read file, set
up what the real BIOS leaves behind (vector tables, stacks, the BIOS
service calls programs use, the slave CPU start) and jump to the program.
The recompiler's input becomes "loaded image + load address + entry
points", so it stays generic. Recompiled code is checked against RAM at
run time, so code that changed (or that the recompiler never saw) runs in
the interpreter and is logged for a second recompile pass.

As in every step, each test program must give exactly the same result
interpreted and recompiled.

## Sources used

Public Sega documentation (Programmer's Guide: disc format standard and
System Program User's Manual, read on infochunk.com) for the IP.BIN layout,
the first-read file rule, the default stacks, the vector numbers, the
service calls and their calling rules. The addresses of the service call
pointers in work RAM (0x06000300 and on) come from the free iapetus
library's `bios.h`; only the addresses are used, no code. Where the
sources are silent, the choice is ours and is listed under
"Simplifications".

## What gets built

1. **Disc images** (`runtime/disc/disc.[ch]`):
   - `.iso` (2048-byte sectors), `.bin` alone (2352-byte raw sectors), and
     `.cue` sheets with one `FILE ... BINARY` and tracks of type
     `MODE1/2048`, `MODE1/2352` or `AUDIO` (audio is noted for step 10,
     but track 1 must be data).
   - `disc_read(disc, lsn, buf)` gives the 2048 user bytes of a sector of
     track 1 (LSN = FAD - 150). For raw sectors the 12-byte sync pattern
     and the mode byte are checked; EDC/ECC are not.
   - ISO 9660: primary volume descriptor at LSN 16, the root directory,
     and file lookup. The first-read file is "file identifier 2": the
     first record of the root directory after `.` and `..`.
   - Every malformed input gives a clear error, never a crash: short
     file, bad sync, unknown track type, track 1 audio, missing
     descriptor, directory records running past their sector, file
     beyond the end of the disc.
2. **IP.BIN** (`runtime/disc/ip.[ch]`): parse and check the 256-byte
   system ID: hardware ID `SEGA SEGASATURN `, product number, version,
   date, area codes, peripherals and title (kept for display), IP size
   (0x1000-0x8000, multiple of 4), master and slave stacks (0 = default),
   first-read address (long-aligned, from 0x06002000 + IP size up to
   0x06100000; 0 is refused because there would be nothing to run) and
   size. The security code and area code that follow are Sega's code: we
   neither need nor check them, and our own test discs leave them zero.
3. **HLE BIOS** (`runtime/hle/hle_bios.[ch]`), written in C. It works
   through "HLE trap points": addresses in the BIOS area (0x00000000-
   0x000FFFFF) that stand for a BIOS routine. When a CPU reaches one, the
   runtime calls the C routine instead of running an instruction. A trap
   point is always reached by a taken jump (JSR, RTS, RTE, an interrupt),
   so it is an event point, and interpreted and recompiled runs stop and
   take interrupts at the same places. Each routine costs a fixed number
   of cycles and leaves like an RTS or RTE would.
   - **Boot** (`hle_boot`): load IP.BIN (IP size bytes) to 0x06002000 and
     the first-read file to its address; fill both vector tables;
     write the service call pointers and variables; master
     VBR = 0x06000000, R15 = STACK-M or 0x06002000, SR = 0 and the
     cache on (plans/21; first SR = 0xF0 and the cache off), PC = first-read address; SCU interrupts all masked;
     slave off. (The real BIOS also runs the IP's own initial program;
     we skip it, see Simplifications.)
   - **Vector tables**: master at 0x06000000, slave at 0x06000400.
     Exceptions and unused vectors point at trap points: illegal
     instruction and address errors stop in an endless loop (like the
     real BIOS) that the run reports; other vectors return at once (RTE).
     SCU vectors 0x40-0x4D and 0x50-0x5F point at the BIOS SCU
     interrupt routine.
   - **Service calls** (pointers in work RAM; programs do
     `mov.l @(addr),r0; jsr @r0`):

     | Pointer    | Call         | What it does |
     |------------|--------------|--------------|
     | 0x06000300 | SYS_SETUINT  | set the C function for an SCU vector (0 = dummy) |
     | 0x06000304 | SYS_GETUINT  | read it back |
     | 0x06000310 | SYS_SETSINT  | write a vector of the calling CPU's table (0 = default) |
     | 0x06000314 | SYS_GETSINT  | read it |
     | 0x06000320 | SYS_CHGSYSCK | change the clock (0 = 320 dots, 1 = 352 dots) through the SMPC, note it in 0x06000324 (since 2026-12-23, below) |
     | 0x06000330 | SYS_TASSEM   | test-and-set semaphore byte N (0-255), returns 1 if acquired |
     | 0x06000334 | SYS_CLRSEM   | clear it |
     | 0x06000338 | SYS_CHGUIPR  | copy a new 32-entry SCU priority table |
     | 0x06000340 | SYS_SETSCUIM | set the SCU mask (variable, IMS, then clear IST) |
     | 0x06000344 | SYS_CHGSCUIM | mask = (mask AND a) OR b, then the same |
     | 0x06000348 | (variable)   | the SCU mask the program last set |

     The addresses of SYS_TASSEM, SYS_CLRSEM and SYS_CHGUIPR are not in
     the sources above; ours are a guess and are listed under
     Simplifications. Calls a program might make that we do not provide
     (CD player, MPEG card, CD authentication, backup library) point at
     a trap that logs the call and returns 0, so the run shows it.
   - **SCU interrupt routine**: on an SCU interrupt the trap saves the
     registers a C function may change (R0-R7, PR, MACH, MACL, GBR) and
     the SCU mask on the stack, sets SR and the SCU mask from that
     source's entry in the priority table (the BIOS default table: VBI
     0x00F0FFFF, VBO 0x00E0FFFE, HBI 0x00D0FFFC, ...), clears the
     source's IST bit, and calls the registered function with PR set to a
     second trap point. That trap restores the mask and the registers and
     returns from the interrupt. So functions registered with SYS_SETUINT
     are ordinary C functions ending in RTS, as the manual says.
   - **Slave start**: SSHON resets the slave from the BIOS reset vector,
     which now points at a trap: VBR = 0x06000400, R15 = STACK-S or
     0x06001000, then jump to the address in master vector 0x94
     (0x06000250), which programs set with SYS_SETSINT(0x94, entry)
     before SSHON. If nothing was set, the slave waits in a loop trap.
   - **On-chip defaults**: external vector mode for the IRL lines (ICR),
     so SCU interrupts arrive with the SCU's vector numbers, and the
     on-chip vector numbers the manual lists (SCI 0x60-0x63, FRT
     0x64-0x66, WDT 0x68, BSC 0x69, DMA 0x6C/0x6D, DIVU 0x6E), on the
     master at boot and on the slave at SSHON. Interrupt priorities stay
     0: the sources disagree on the FRT input capture level (15 or 1).
4. **Interpreter hook** (`runtime/sh2/sh2.[ch]`): an optional trap
   callback and address range on the CPU. `sh2_step` calls it after the
   event-point check when PC (cache-area bits removed) is in the range.
   The recompiled-code dispatcher (`rc_run`) sends trap points straight
   to the interpreter and does not log them as missing code.
5. **Recompiler input** (`tools/satdisc`, a small host tool):
   `satdisc info DISC` prints the IP.BIN fields and the first-read file;
   `satdisc extract DISC -o first.bin` writes the first-read file and
   prints `-b ADDR -e ADDR` for `sh2recomp`. `sh2recomp` gets one new
   option, `-E FILE`: extra entry points, one per line (comments with
   `#`), so a log from a run can feed a second recompile pass. The
   recompiler still knows nothing about the Saturn.
6. **Code checks at run time** (`sh2recomp` output and `rc_runtime`):
   - For each generated function, `sh2recomp` emits the address ranges
     of the instructions it translated and an FNV-1a hash of their bytes.
   - The machine keeps a "code write" counter that goes up when a write
     lands in a 4 KB page of work RAM that holds recompiled code (bus
     writes from either CPU and DMA, at any mirror or cache area).
   - Before entering a function, the dispatcher re-hashes it only if the
     counter has changed since it last checked. If the bytes no longer
     match, the function is marked stale and the code runs in the
     interpreter from there on; the address is logged (as "changed
     code"). Missing code is logged as before.
   - `rc_write_log(FILE)` writes missing and changed addresses in the
     `-E` format.
   - The counter and the stale marks live outside the compared machine
     state; they change which path runs, never what it computes.
7. **Test discs** (`tools/mkdisc`): builds our own disc images from our
   own files: an IP.BIN made from a header file (our own text; security
   and area code areas left zero), ISO 9660 volume and root directory,
   and the files in the order given (the first is the first-read file).
   Output as `.iso` or as `.bin` + `.cue` with 2352-byte raw sectors
   (sync, header, user data; EDC/ECC left zero).
8. **Disc test harness** (`tests/harness/disctest.c`): builds a disc
   from a test program (`; DISC` header line, below), boots it through
   the HLE BIOS, and runs it interpreted and recompiled at Q = 1, 16, 200
   with EXPECT lines and the full state comparison of step 4.
9. **Tests**:
   - `tests/harness/disc_unit.c`: ISO and BIN/CUE read the same bytes;
     every malformed-input case above gives its error; IP.BIN field
     checks (each bad field refused); first-read file lookup; HLE boot
     state (vector tables, pointers, registers, mask).
   - `tests/disc/*.s` programs, booted from discs:
     - `boot.s`: the state the BIOS leaves (stacks from the header and
       the defaults, VBR, mask variable, IP.BIN at 0x06002000).
     - `uint.s`: SYS_SETUINT handlers written as plain functions (RTS)
       on V-blank and H-blank from the blanking stand-in, priority table
       effects, SYS_GETUINT, SYS_CHGSCUIM/SYS_SETSCUIM and the mask
       variable.
     - `sint.s`: SYS_SETSINT/GETSINT with an RTE handler, TRAPA through
       the BIOS vector table.
     - `slave.s`: SYS_SETSINT(0x94, entry), SSHON, the slave runs with
       the BIOS stack and VBR; semaphores between the two CPUs.
     - `selfmod.s`: the program overwrites one of its own routines and
       copies another into RAM, then calls both: the changed one must run
       in the interpreter (stale count > 0 in the recompiled run) and
       results stay identical.
     - `files.s` on a disc with several files: the first-read file is the
       first in the root directory, whatever its name.
   - Second pass: `uint.s` and `slave.s` are recompiled from the
     first-read entry only, run, the log is fed back with `-E`, and the
     second build must run with no missing code.
   - Each disc test runs from both `.iso` and `.bin`/`.cue`.

## Test program format additions

```
; DISC    [stackm=ADDR] [stacks=ADDR] [first=ADDR] [files=N] [format=iso|cue|both]
```

A `DISC` program is assembled with `.base` equal to its first-read
address and booted through the HLE BIOS. `SATURN` options (pads,
blanking) still apply.

## Simplifications (each noted so later steps can revisit)

- The IP's own initial program (after the security and area code) is not
  run; the BIOS jumps straight to the first-read address. Homebrew whose
  initial program does real work will need this revisited in step 12.
- Our guesses, to check against a free reference when one turns up: the
  addresses of SYS_TASSEM (0x06000330), SYS_CLRSEM (0x06000334) and
  SYS_CHGUIPR (0x06000338); the semaphore bytes at 0x06000B00; the
  priority table at 0x06000A80; the BIOS routine clearing the IST bit
  before calling the function; the slave entry
  in master vector 0x94 (one Sega document says 0x94, another 0x164).
- No CD block yet: the BIOS loads the files straight from the image.
  Reading files at run time comes with the CD block in step 10.
- Fixed cycle costs for every BIOS routine, and no BIOS-area wait
  states.
- The code write counter works per 4 KB page; programs that write data
  next to their code trigger re-hashing often. Speed work is step 12.
- SH-2 cache: code changed while an old copy sits in the instruction
  cache is not modelled (fetches do not go through the cache).

## How the checks are proven

New entries in `scripts/breaks.sh`, each in a scratch copy: raw sectors
read at the wrong offset, CUE track type ignored, first-read file taken
as the last directory entry, IP size check off by one, default master
stack wrong, vector 0x94 read from the slave table, SYS_SETUINT handler
called without saving R0-R7, IST not cleared by the SCU routine, mask
variable not updated by SYS_CHGSCUIM, priority table ignored, TASSEM
always succeeding, trap points logged as missing code, hash not checked
(stale code runs recompiled), code write counter not bumped by 16-bit
writes, `-E` file ignored, the disc harness not comparing state.

## Exit criteria

- All step 1-4 checks still pass; step 5 unit tests and disc programs
  pass, identical interpreted and recompiled at every Q, from ISO and
  BIN/CUE.
- Self-modifying code is caught by the run-time hash, and the second
  recompile pass removes all missing code for the two-pass tests.
- Every deliberate break is caught; the real tree passes.
- Clean build with `-Wall -Wextra`.
- Nothing committed until Serge says "Commit step 5".

## Result (2026-12-03)

`scripts/check.sh`: 308 PASS, 0 FAIL, no compiler warnings (generated C
included). `scripts/breaks.sh`: 133 of 133 deliberate breaks caught (102
from steps 1-4, 31 new).

- All step 1-4 checks still pass.
- 5 unit test groups (`tests/harness/disc_unit.c`): ISO, BIN/CUE and BIN
  alone read the same bytes; malformed images, cue sheets and
  directories are refused; IP.BIN ranges checked at both edges; the
  first-read file lookup; the whole state after an HLE boot.
- 7 disc programs (`tests/disc/`), each booted from `.iso` and `.cue`
  (same machine after boot), run at Q = 1, 16 and 200 and recompiled in
  two passes: first from the first-read address alone, then with the
  log of interpreted addresses fed back through `-E`. Every second pass
  has no missing code, except the copied routine in `selfmod.s` that is
  not in the image at all.

### What turned up along the way

- The SCU's vector numbers only reach the CPU when the BIOS puts the
  interrupt controller in external vector mode (ICR); without it the
  SH-2 uses auto-vectors and the wrong routine runs. The HLE BIOS now
  sets ICR, as the real BIOS must.
- The slave's entry "vector 0x94" is the master's table entry at
  0x06000250, which programs fill with SYS_SETSINT(0x94, entry) before
  SSHON. SYS_SETSINT therefore accepts numbers up to 0xFF.
- A program that never changes its code must report no changed code;
  this check was added so a broken hash cannot hide behind the
  interpreter giving the same answers.
- The step 4 state comparison moved to `tests/harness/satcompare.c` so
  both Saturn harnesses share it.

### Follow-ups

- Run the IP's own initial program when homebrew needs it (step 12).
- Check our guessed addresses (SYS_TASSEM, SYS_CLRSEM, SYS_CHGUIPR,
  semaphores, priority table) against a free reference.
- CD block reads at run time come in step 10.

## SYS_CHGSYSCK changes the clock (2026-12-23, asked for by Serge)

Until now the call only noted the mode, so a 352-dot program ran with the
320-dot clock: 6.6% too much sound for each frame. The front end threw the
extra sound away and movies ran 6.6% long.

- The call now gives the SMPC its CKCHG352 / CKCHG320 command, which stops
  the slave and the sound CPU, resets VDP1, VDP2, the SCU and the SCSP and
  ends with an NMI. The BIOS takes that NMI itself (the program's own
  routine is put back afterwards), clears the DMA controller's NMI flag and
  writes the SCU mask from 0x06000348 again. SR and stack are kept.
  Yabause's bios.c gave the order of things; no code was copied.
- Second fault behind it: the SCSP reset also set the sound's time to 0, so
  every sample since power-on was made again. It now goes on from the change.
- A save state from before (0x06000E0C is not 1) that asked for mode 1 gets
  the 352-dot clock on load. Checked with a real one from Virtua Fighter 2.
- Not modelled: the call waits only for the SMPC command, not for V-blank
  edges, and the on-chip units a real standby resets keep their settings.

Tests: `disc/clock`, `disc/clock-sound`, `saturn-unit/events`,
`disc-unit/boot`; breaks `chgsysck-*`, `ckchg-sound-from-zero`,
`old-state-slow-clock`.

Serge's 28 discs, 66 seconds each with scripted buttons, before and after:
all run to the end. 11 ask for mode 1 and now get it (Burning Rangers, Die
Hard Arcade, Nights, Radiant Silvergun, Sega Rally, Sonic X-treme, Victory
Goal, Virtua Cop, Virtua Fighter, Virtua Fighter 2, Virtual On).
Pictures differ in 13 discs, by eye only in timing. Movies: Virtual On 7800
frames 138.7 s before, 130.3 s now; Virtua Fighter 2 9000 frames 160.1 s
before, 150.3 s now.
