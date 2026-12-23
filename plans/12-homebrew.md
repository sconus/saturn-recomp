# Step 12: homebrew hardening

Status: started 2026-12-05 (Serge approved step 12).

## Goal

Run Saturn homebrew that its authors released for free, fix what breaks
in the generic recompiler or runtime, and turn every difference from real
hardware into a small check of our own in `scripts/check.sh`. Accuracy
first; performance work comes later.

Rules, as in every step: the recompiler stays generic (nothing for one
program), never commercial discs, never Sega's BIOS. Every new check is
proven by a deliberate break in a scratch copy (`scripts/breaks.sh`).

## Test material

Downloaded from the authors' own release pages, each licence read first.
The discs are kept outside the repository, in
`~/Desktop/CLAUDE/saturn-homebrew/` (with each licence beside them); the
repository only gets our own checks.

| Disc                | Author           | Licence    | Uses            |
|---------------------|------------------|------------|-----------------|
| Disasteroids        | slinga-homebrew  | MIT        | Jo Engine / SGL |
| Sweeper Squad       | slinga-homebrew  | Apache-2.0 | Jo Engine / SGL |
| Save Game Copier    | slinga-homebrew  | GPL-3.0    | Jo Engine / SGL |
| Pong (12 players)   | slinga-homebrew  | MIT        | Jo Engine / SGL |
| Twelve Snakes       | Slinga           | MIT        | Jo Engine / SGL |
| Flicky's Flock      | Slinga           | MIT        | Jo Engine / SGL |
| 480P Mode Demo      | Slinga (from Charles MacDonald's code) | MIT | direct hardware |

Their cue sheets name CD audio tracks as WAV files that the releases do
not include, so a `data.cue` with the data track alone is used beside
them. (WAV tracks in cue sheets are not supported; noted for later.)

## What broke, and the fixes

All found by running the discs, following the program in a scratch
debugger (break points, memory watches, a CD command log), and checking
the hardware behaviour against the VDP1/VDP2/SCU manuals, Mednafen and
Yabause (where both agree, or Mednafen notes a hardware test).

1. **SYS_CHGUIPR pointer** (Disasteroids halted). SGL calls it through
   0x06000280 (Yabause's BIOS table); we had guessed 0x06000338.
2. **CD block address decoding** (Save Game Copier filled memory with
   0xFF). The CD block answers whenever address bits 12-14 are zero and
   decodes the register from bits 2-5 only, so the data port has mirrors
   such as 0x25898000, which SGL's file routines read. A 32-bit read with
   address bit 19 set takes one word and returns it twice (Mednafen,
   tested on hardware).
3. **Data answers** (same disc). Commands that answer with data (Get TOC,
   hardware and session info, buffer and selector queries, file system
   scope, file info) put the status alone in CR1's high byte, with a low
   byte of 0: SGL's Get TOC reads CR1 low and CR2 as one 24-bit count.
   Get Hardware Info's CR4 is the drive version 0x0600.
4. **IP.BIN size** (Pong was refused). The minimum is 0xE00 plus 0x20 for
   each area code letter, not a flat 0x1000.
5. **SMPC direct pad mode** (480P demo jumped to 0). With the port's
   IOSEL bit set, the program drives TH/TR and reads the pad's four data
   lines itself, one nibble per TH/TR setting, active low.
6. **640-dot sprites** (480P demo, white right half). In the hi-res modes
   each 16-bit framebuffer word is one normal-width dot, shown on two
   screen dots; in VDP1's 8-bit mode a word holds two dots, high byte
   first.
7. **Interlace** (480P demo, Sweeper Squad). The ODD flag (TVSTAT bit 1)
   flips at each field and an odd field is one line shorter (263 + 262);
   not interlaced it stays 1. In double-density interlace the picture has
   448/480/512 lines, VCNT is the field line times two plus 1 in an even
   field, windows ignore bit 0 of Y, and rotation parameters and the
   sprite framebuffer go by field line. VDP1 with FBCR DIE draws only the
   lines whose bit 0 equals DIL, each into framebuffer row y / 2.
8. **Disc changed after boot** (Sweeper Squad loaded nothing). The CD
   block powers on with DCHG set in HIRQ; the real BIOS has seen the disc
   by the time a game starts, so the HLE boot clears it. SGL's GFS_Init
   reads a set DCHG as an opened tray (error -13) and gives up.
9. **Session 1 start** (same disc). Get Session Info for session 1
   returns a start of 0, not FAD 150: SGL adds 150 itself and otherwise
   reads the volume descriptor from the wrong sector (Mednafen and
   Yabause agree).

The recompiled Disasteroids (made with `scripts/mkapp.sh`) matches the
interpreter's picture exactly at frames 600, 1200 and 1500.

## Decisions and simplifications

- Each frame is one field. The window shows the whole double-density
  picture every field (both fields' lines), drawn from the current VRAM,
  not a weave of two fields drawn at different times.
- Line scroll and vertical cell scroll in double density use the picture
  line as in normal modes (an approximation; no homebrew here shows a
  difference).
- The sprite layer shows the current framebuffer by field line; a VDP1
  program that draws the two fields into one framebuffer with DIE/DIL is
  shown one field at a time (each field's lines twice), not woven.
- With TL set as an output in direct pad mode, TL still reads 1 (not
  checked: no source says otherwise and nothing here uses it).

## Checks added (in `scripts/check.sh`)

- `disc-unit`: the BIOS pointer at the literal address 0x06000280 is the
  CHGUIPR trap; IP size limits for 4 and 8 area codes.
- `cd-unit/status`: session 1 starts at 0; hardware info CR4 0x0600.
- `cd-unit/homebrew`: no DCHG after the HLE boot; the data answers' CR1
  is the status alone.
- `cd-unit/data-port`: through the bus, the data port mirror at
  0x25898000, a 32-bit read there takes one word, 0x25818000 takes two,
  and 0x25819000 is not the CD block.
- `saturn-unit/map`: a CS2 address with bit 12 set is not the CD block.
- `saturn-unit/smpc-direct`: the four TH/TR nibbles, outputs read back,
  no pad.
- `vdp2-unit/interlace`: ODD per field, 263/262-line fields, VCNT doubled
  in double density, single density unchanged.
- `vdp2-unit/render`: double-density height and windows.
- `vdp1-unit/hires-interlace`: 640-dot sprites at 16 and 8 bits, sprites
  by field line in double density, FBCR DIE/DIL.

## Exit criteria

- Every disc above boots and reaches its title screen or menu.
- `scripts/check.sh` all PASS; every new check caught by a deliberate
  break in `scripts/breaks.sh`.

## Later

- WAV tracks in cue sheets (the releases' CD music).
- Performance: fewer scheduler switches, faster memory paths.

## Result (2026-12-05)

- All seven discs boot and reach their title screen or menu; the 480P
  demo shows all 14 modes (320/352/640 wide, 224 to 512 lines).
- Recompiled apps match the interpreter: Disasteroids at frames 600, 1200
  and 1500, Sweeper Squad (double-density interlace, 704 x 480) at frame
  1300, made with `scripts/mkapp.sh` from the data-only cue sheet.
- `scripts/check.sh`: 602 PASS, 0 FAIL (5 new check groups, 3 groups
  extended).
- `scripts/breaks.sh`: 29 new breaks, all 29 caught on the first run.
- Not covered by a check: rotation parameters and mosaic by field line in
  double density (no homebrew here uses them), and the pictures of the
  homebrew discs themselves (they are not in the repository).
