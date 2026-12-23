# Step 14: speed, and fewer black screens

Status: done 2026-12-06, waiting for "Commit step 14" (Serge approved step 14).

## Why

Two commercial discs Serge tried showed the two problems this step is
about: one stayed black, the other ran far below 60 FPS. Those discs are
never run, traced or tuned against here. Everything in this step is
measured and checked only with the free homebrew of step 12
(`~/Desktop/CLAUDE/saturn-homebrew/`, licences beside each disc) and our
own test programs. The recompiler and the runtime stay generic: nothing
is written for one program.

Rules, as in every step: accuracy first (a speed change must not change
what the machine does, checked by the existing picture and state
comparisons), every new check proven by a deliberate break in a scratch
copy, commit only on "Commit step 14".

## What the first measurement shows

Sweeper Squad, recompiled app, 1200 frames headless with no frame pacing
on the Mac Studio (M2 Max): **22.7 s, about 53 FPS**. A real Saturn
does 60, so even simple homebrew is below full speed. A sample of where
the time goes (macOS `sample`, 10 seconds):

| Part                                   | Share |
|----------------------------------------|-------|
| VDP2 picture (drawing the screen)      | ~59%  |
| Both SH-2s (recompiled code, bus, on-chip timers, cache) | ~28% |
| Sound (SCSP slots and DSP, 68000)      | ~6%   |
| VDP1 drawing                           | ~1.5% |
| Scheduling between the CPUs and the rest | the remainder |

So the VDP2 picture is the first target by far, then the CPU side.
(The table for all seven homebrew discs goes in the Result.)

## Part A: measuring

1. `--profile` for the app and satview: at the end of a run, print how
   much real time went to each part: master SH-2, slave SH-2, VDP2
   picture, VDP1 drawing, sound (SCSP + 68000), CD block, scheduling and
   the front end (window, rewind). Clock reads around calls that already
   exist, so it costs next to nothing and is off by default.
2. `scripts/bench.sh DISC...`: builds the app for each disc given and
   prints the unpaced FPS over 1200 frames (and the --profile split).
   The discs are passed in; none are in the repository.
3. FPS before and after for every homebrew disc, in the Result below.

## Part B: speed, with the same results

Every change here must leave every picture test and every state
comparison exactly as it is.

1. **VDP2 picture by lines, not by dots.** Today every dot of every
   screen works out its plane, page, cell and pattern name from scratch.
   Instead each scroll screen draws a whole line into a line buffer,
   reading a pattern name once per cell; screens that are off or hidden
   are skipped; the window tests are done once per line where the window
   allows. The dot-by-dot renderer stays as the reference: a new check
   draws every picture test both ways and they must match dot for dot,
   and the bench does the same on homebrew frames.
2. **Finding recompiled code.** The dispatcher looks up each block with
   a binary search over all blocks. A direct table by address makes it
   one step.
3. **Scheduling.** The two SH-2s take turns every 16 cycles, and every
   turn asks the whole machine for its next event. Keep that time slice
   (it is part of the accuracy), but remember the next event until
   something changes it, and skip on-chip timer work that is not due.
4. **Waiting loops.** Games often spin in a tight loop reading one RAM
   word until the other CPU or an interrupt changes it. When the
   recompiler sees a loop that only reads RAM, compares and branches
   back, and one pass round it changes nothing, every further pass until
   the CPU's next stop would be the same, so the runtime jumps straight
   there (whole passes, same cycle count). Exact by construction; checked
   against the interpreter, which still runs every pass.
5. **Sound.** Skip the SCSP DSP when its program is empty and slots that
   are silent and stay silent; same samples out (the existing WAV
   comparisons).
6. More only where the profile points after these.

Not in this step: raising the 16-cycle slice or skipping frames, which
would trade accuracy for speed.

## Part C: black screens

We cannot look at the discs that go black, so this part does two things:
makes the app say why a screen is black, and fills the gaps that the
homebrew never touched but commercial games commonly use.

1. **Why is it black?** If the display stays off (or one flat colour)
   for 10 seconds, the app shows a small "NO PICTURE" note with the most
   likely reason in one line, and writes `report.txt` beside the game's
   settings: where each CPU spends its time (and, for a waiting loop,
   which address it is waiting on), BIOS calls we do not provide and who
   called them, CD block commands we refused, reads and writes to
   nothing, illegal instructions and address errors, code that had to be
   interpreted, and the display registers. `--report F` writes the same
   in a headless run. Each reason is tested with a small program of our
   own that does that wrong thing on purpose.
2. **Backup library.** Today every backup library call (BUP_Init,
   Format, Stat, Write, Read, Delete, Dir, Verify, GetDate, SetDate,
   SelPart) is "not provided". Many games call BUP_Init at start, so this
   is a likely cause of a game going nowhere. Provide it on our backup
   RAM file, in the real internal backup RAM layout, following the
   documented calls (Sega's backup library manual, Yabause's bios.c for
   where it differs), tested with our own programs.
3. **Other gaps.** Go through the BIOS calls, CD block commands (the
   MPEG card queries, which must answer "no card"), SMPC commands, SH-2
   exceptions and VDP modes that the homebrew never used, list what is
   missing in this plan, and fill what is documented, each with its own
   test. Anything that cannot be done from documentation is listed, not
   guessed.

## Tests

- vdp2 line renderer against the dot renderer on every picture test.
- Unit checks for the address table, the next-event cache and the
  waiting-loop skip (a loop that must be skipped, loops that must not:
  one that writes, one that reads a device register, one that counts).
- The existing interpreter-vs-recompiled state comparisons, which now
  also cover waiting loops.
- Backup library and BIOS/CD/SMPC gap programs.
- Report checks: each test program's report names the right reason.
- --profile prints every part and they add up to the run time (within a
  few percent).
- Breaks for each of these, as usual.

## What was done

Part A, measuring:
- Profiled with macOS `sample` on the homebrew apps (no `--profile`
  option was added: `sample` gave the split with no code in the runtime,
  so item A1 is left out). `scripts/bench.sh OUTDIR [--build] NAME=DISC...`
  builds the apps and prints the unpaced FPS.

Part B, speed with the same results:
1. **VDP2 picture.** Every per-frame setting (colour RAM turned into
   colours once per frame, the screens, windows, sprites, rotation
   tables) is worked out once per frame instead of once per dot. A cell
   cache keeps a screen's pattern name until the dot moves to the next
   cell. The lines are drawn in bands on 4 threads (macOS GCD;
   `vdp2_render_threads`, 1 = no threads). The old dot renderer is kept
   as `tests/harness/vdp2_ref.c`, and every picture test is drawn by
   both, threaded and not, and must match dot for dot (`vdp2line/*`).
   4-6 times faster (Sweeper's 704x480 frame: 10.7 ms to 1.75 ms).
2. **Finding recompiled code.** A hash table replaces the binary search.
3. **Code-change checks per 16-bit word** instead of per 4 KB page: data
   written next to code no longer makes all the code be checked again
   (Disasteroids spent 39% of its time on that). The SH-2 cache counts
   its own changes (`cache_gen`), so code is also checked again when the
   cache is purged or changed.
4. **Waiting loops.** The recompiler marks short backward loops that only
   read, compare and branch (no stores, no calls). At the back jump, if
   the pass changed no register and the cache filled nothing, the
   runtime skips the passes up to the CPU's next stop, or up to when a
   read could give a different value: RAM and ROM never change by
   themselves, the FRT flags change at the timer's next event, and any
   other device register stops the skip. The slave CPU's FRT polling loop
   in Jo Engine homebrew is the big one (about 65 million passes skipped
   in 1200 frames). The interpreter-against-recompiled state comparisons
   all still match.
5. Sound: not changed. After the above it is about 6% of the time.

The 16-cycle slice between the CPUs is unchanged (accuracy).

Part C, black screens:
1. **Report.** `runtime/saturn/report.c`: if there is no picture
   (display off, or one flat colour) for 10 seconds, the app shows "NO
   PICTURE" and the likely reason in one line, and writes `report.txt`
   in the game's prefs folder. `--report F` writes it in any run. It
   lists where each CPU spends its time with the code there (for a
   waiting loop, the address it reads), BIOS calls we do not provide
   and which pointer they went through, CD block commands refused, reads
   and writes to nothing, CPU errors (the BIOS's halt after an illegal
   instruction or address error), what had to be interpreted, and the
   VDP2 registers. The reason, in order: CPU error, BIOS call not
   provided, CD command refused, display never on, one colour. Tested by
   `tests/report/*.s` (one program per reason, each with the text its
   report must hold) and a 590-frame run that must not count as a black
   screen yet.
2. **Backup library** (`runtime/hle/hle_bup.c`): BUP_Init, SelPart,
   Format, Stat, Write, Read, Delete, Dir, Verify, GetDate and SetDate
   on the internal backup RAM, in its real layout (64-byte blocks, a
   block list per file). Following Sega's backup library manual and
   Yabause's bios.c; Jo Engine's backup.c was used to check the call
   offsets. Only the internal device (0) exists; a cartridge or floppy
   answers "no device". Tested by `tests/disc/bup.s` (and through the
   recompiler).
3. **Other gaps.** The MPEG card: Get Hardware Info answers as Mednafen
   does (no card), and MPEG commands (0x90-0x9F) are refused. Yabause
   answers some of them as if a card were there; the sources disagree and
   there is no card here, so this stays as it is and the report shows
   when a program asks. The BIOS pointers still not provided (CD player
   0x0600026C, 0x270, MPEG card check 0x274, 0x288, 0x298, 0x29C, 0x2CC)
   return 0 and are counted; Yabause's own versions of 0x274 and 0x29C
   do nothing either. Save Game Copier calls the MPEG card check once and
   carries on. SMPC commands, SH-2 exceptions and VDP modes: nothing
   missing was found that the documentation we have describes; left as
   is.

Changed for users: save states made by step 13 do not load (the machine
grew), and the app refuses them with its usual message.

## Result

Unpaced FPS, 1200 frames headless, Mac Studio M2 Max (a real Saturn does
60):

| Disc                 | Before (step 13) | After | Faster |
|----------------------|-----------------:|------:|-------:|
| Sweeper Squad        | 54.2  | 131.9 | 2.4x |
| Disasteroids         | 72.9  | 168.2 | 2.3x |
| Save Game Copier     | 113.3 | 190.9 | 1.7x |
| Pong                 | 107.0 | 201.7 | 1.9x |
| Twelve Snakes        | 121.4 | 219.5 | 1.8x |
| Flicky's Flock       | 114.6 | 184.9 | 1.6x |
| 480P Mode Demo       | 285.4 | 319.1 | 1.1x |

Every homebrew disc is now well above 60 even unpaced, so a game that
needs about twice the work of Sweeper Squad should still hold 60.

Checks: `scripts/check.sh` 706 PASS / 0 FAIL (648 before this step).
Breaks: 17 new in `scripts/breaks.sh`, all caught. On the first run 4 were
missed (cache purge not counted, a waiting loop with a store, the FRT
flag treated as never changing, a PC-relative literal not rounded); they
are caught now by `tests/disc/idle.s`, `tests/disc/cachepurge.s` and a
`tests/report/bios.s` whose load sits at an address that is not a
multiple of 4.
