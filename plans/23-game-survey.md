# Step 23: testing the owner's own discs in depth

Serge said "yes do step 23" on 2026-12-19. The folder held three games, so
each was tested in depth (first part). Serge then added 25 more discs, and
all 28 were run (second part, below).

1. A tool outside the repository (`saturn-tools/survey.c`) plays a disc
   with scripted buttons, saves a picture at every mark, and prints what
   the runtime could not do: unmapped reads and writes, unsupported BIOS
   calls, cut sprite lists, time without a picture, what a wait is for.
2. Each game: start, menus, every mode, play.
3. Each fault found is fixed for every program, with a test of our own
   and a deliberate break.
4. All games, the homebrew and the outside suites run again and compared.

Pictures and tables stay outside the repository.

## First part: three games

Games: Gale Racer, Taito Chase H.Q. + S.C.I., Virtua Racing. Three
faults, all in the runtime, all older than this step:

| Seen | Cause | Fix (for every program) |
|------|-------|-------------------------|
| Virtua Racing: no button works | INTBACK gave the pads during V-blank. The real SMPC reads them after V-blank OUT, and with the time optimization (IREG1 bit 1 clear) just before the next V-blank IN | `smpc.c`: the pad part waits (`read_pads`, `smpc_vblank_out`) |
| Virtua Racing: first logo broken | While seeking, the drive reported the old position. Going back on the disc, that was past the end of the file; the game took the read for finished, started it again and got the first sector twice | `cdblock.c`: the target is reported once the command has answered; a play that does not move the pickup lets a seek go on |
| S.C.I.: freezes while driving, cars and roadside objects missing | The second CPU purges its cache with a word write to CCR, an 8-bit register. We took the high byte, so nothing was purged and it built its half of the sprite list from old values | `sh2_onchip.c`: a word at the timer registers, DRCR1 and CCR carries the value in its low byte; a word read of CCR gives it twice |

The rules are Mednafen's (smpc.c, cdb.c, sh7095.inc), read for reference.

Tests: `saturn/smpc_vblank`, `saturn-unit/smpc-pad-time`, more in
`cd-unit/drive`, `unit/word-access`; eleven breaks, all caught.

Run again: every mode of Virtua Racing up to driving (Arcade, Grand Prix,
Practice; options screens), Chase H.Q. and S.C.I. stage 1, Gale Racer as
before (14 pictures identical). No unmapped access, unsupported BIOS call
or cut sprite list in any run. YabauseUT as before. 34 of 49 homebrew
pictures are identical; 15 (Disasteroids, Sweeper Squad, Flicky's Flock)
show the same screens with moving things a little elsewhere. With the old
pad timing alone put back they are identical again.

Not tested: whole races to the finish, later stages, two players, sound by
ear. The runs were scripted and looked at as still pictures.

## Second part: 28 discs

Every disc was played for about 80 seconds of game time with the same
scripted buttons, 16 pictures each, and again after every fix.

Before: 5 discs refused, others stopped or had wrong pictures. Now all 28
start and reach play (driving, a match, a level). What each showed to
be wrong, fixed in the runtime for every program:

| Seen | Cause | Fix |
|------|-------|-----|
| Virtua Fighter, Virtua Cop, Sega Rally refused | The program may be loaded over the tail of IP.BIN | `ip.c` |
| A cue sheet naming its file with another computer's folders refused | | `disc.c`: the bare name is looked for beside the sheet |
| Victory Goal, OutRun, Virtua Cop stop at once | IP.BIN's own start-up code was skipped; it can set the stack, jump elsewhere or be part of the program | `hle_bios.c` runs it, with the ROM pointers, work room and header copy it uses |
| Programs reading the BIOS's tables directly | Ours lay elsewhere | `hle_bios.h`: interrupt functions at 0x06000900 + 4 x vector, an empty function in every free one |
| OutRun, Virtual On: "saved file could not be loaded" | BUP_Dir on a device that is not there answered 1, taken for one file | `hle_bup.c`: 0 files; BUP_Init puts the table of calls into the work room |
| Games that need a RAM cartridge | None was modelled | `saturn.c`: 1 or 4 MB with its number and waits; `--cart none\|1m\|4m`, 4m unless told otherwise |
| Virtua Fighter 2 stops at loading | CPU DMA copied everything at its end; the game reads the first bytes at once | `sh2_onchip.c`: units are copied as their time comes |
| OutRun without sound | The 68000's RESET did nothing; on this board it restarts the CPU | `m68k.c`, `sound.c` |
| Mega Man 8, Shinobi Legions (pause), Albert Odyssey: parts of the picture erased or left | VBE was looked at too late, and the erase had no time limit | `vdp1.c`: VBE as the V-blank begins, 8 cycles a line and 8 a unit |
| Victory Goal: pictures sent line by line came out wrong | SCU DMA registers were locked during a transfer and a second start was lost; the CPUs ran on | `scu.c`, `scu_dma.c`: registers can be written, one start waits, a transfer with work RAM holds both CPUs' bus |
| Mega Man 8's film: wrong strips | Vertical cell scroll read one entry per column | `vdp2_render.c`: one per access slot, in the hardware's order |
| World Heroes Perfect: plain backgrounds | It never sets the scroll steps: the BIOS leaves them at 1.0 | `hle_bios.c` |
| Sonic X-treme: black boxes round the sprites | In 16-bit textures every value below 0x4000 is transparent, and 0x4000-0x7FFF an end code | `vdp1_draw.c` |

Sources: Mednafen and Yabause, read for reference.

How far each disc was seen: all 28 in play, with two provisos. Victory Goal
was seen up to the players' pitch before kick-off, Crimewave in its own
demo of the game and its menus.

Looked wrong but is right: Radiant Silvergun's title is half black in the
game's own map; Virtual On shows static between scenes; Crimewave's film
goes on until START is held for a moment.

Tests: `saturn-unit/cart`, `app/cart`, `record/step22-state`, and more in
`disc-unit`, `disc/boot`, `disc/bup`, `unit/dma`, `scu-unit/dma`,
`scsp-unit/machine`, `vdp1-unit/fields`, `erase`, `edges`,
`vdp2-unit/access`; a deliberate break for every fix.

Save states from before still load (version 5; `move_tables`).

Not tested: anything past the first minutes, two players, sound by ear.
Known and left: a queued SCU DMA starts with the registers as they are at
the end of the running one; Albert Odyssey lets the VDP1 run in a list
without end (our limit stops it; the picture is right); games write to the
empty part of the cartridge bus, which is counted but harmless.

Compared with the first part: the outside suite (YabauseUT) gives the same
results line for line. 32 of 49 homebrew pictures are identical; 17 (the
same three games with moving things, Disasteroids, Sweeper Squad and
Flicky's Flock) show the same screens a little earlier or later.

Full check: 881 PASS, 0 FAIL. Speed as at step 22 (within 1%). An app made
from one of the new discs (Virtua Fighter) was played by script as well.
