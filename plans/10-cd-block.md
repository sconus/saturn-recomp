# Step 10: CD block (high level)

Status: started 2026-12-04 (Serge approved step 10).

## Goal

Make the CD block work the way a program sees it: the host registers
(HIRQ, its mask, the four command registers, the data transfer
register), every CD command a program issues (drive, status, TOC,
subcode, the 24 selectors with their filters and buffer partitions,
sector data in and out, copy and move, the CD block's own ISO 9660
file system), sector reading in time with the disc spinning, and CD
audio tracks played into the SCSP. It reads the same disc images as
step 5 (.iso, .bin, .cue), now with every track, including audio
tracks and mode 2 sectors. As in every step, every SH-2 test program
gives the same result interpreted and recompiled, and the checks are
proven with deliberate breaks.

This is a high-level model: the CD block's own SH-1 processor and its
firmware are not emulated (and no Sega firmware is used). What the
block does is written in C from the documents below.

## Sources used

- Sega's "CD Communication Interface User's Manual" (in the System
  Library User's Guide, ST-162-062094, 1994; antime.kapsi.fi/sega/
  files/) and its earlier edition "External Specification: Saturn CD
  Communication Interface" (ST-38-R1-121093, segaretro.org): the
  registers and HIRQ bits, status codes and flags, the CD report, the
  drive status transitions (table 4.4), play ranges and repeats, the
  periodic response, selectors, filters, partitions, connectors and
  their reset values, sector lengths, the file system (file
  identifiers, the 256-entry file information table, 12-byte file
  information), TOC and session information layouts, copy/move errors.
- Charles MacDonald's Saturn notes as kept on the Yabause wiki
  (wiki.yabause.org, pages CDBlock and CDCommands): the register
  addresses and the command codes and CR1-CR4 layouts (Sega's manual
  gives only the C library functions, not their encodings).
- Where those two say nothing, a few details (the reset signature
  "CDBLOCK" in CR1-CR4, the reset HIRQ value, how each sector length
  code maps to sector offsets, Get Buffer Size's values, the WAIT and
  REJECT rules of a few commands) come from a published description of
  the CD block firmware (github.com/user-none/erings, docs/cdblock).
  It is used as a document, like the AICA notes in step 9: no firmware
  image and no emulator code. Where it disagrees with Sega's manual,
  Sega's manual wins.
- ECMA-130 (the CD-ROM standard) for the sector layout: sync, header,
  mode 1 and mode 2 form 1/2, the EDC (CRC) and the P and Q parity
  (Reed-Solomon) bytes, which the block fills in when it hands out a
  whole 2352-byte sector read from a 2048-byte image.
- Where nothing says, this plan picks a rule and writes it down under
  "Rules decided here".

## What gets built

### 1. Discs with every track (`runtime/disc/disc.[ch]`, `cdsector.[ch]`)

- A .cue sheet may now name several files and tracks (MODE1/2048,
  MODE1/2352, MODE2/2352, AUDIO), with INDEX 00 pregaps and PREGAP
  lines. Each track knows its frame address (FAD) range, its file,
  where it starts in the file and its sector size. A plain .iso or
  .bin is one data track at FAD 150. The lead-out FAD follows the last
  track.
- `disc_read_raw(disc, fad, 2352 bytes)` gives any sector of the disc:
  raw sectors as stored; for 2048-byte images the sector is built
  (sync, header, user data, EDC, P and Q parity as ECMA-130 says);
  audio sectors are 588 stereo 16-bit samples; a pregap with no data
  in the image reads as silence (audio) or a built sector of zeros.
- The file reading of step 5 (`disc_read`, the root directory, the
  first-read file) keeps working and also reads mode 2 form 1 tracks.
- `cdsector.c`: EDC and P/Q parity, MSF/BCD helpers, used by the disc
  layer and by `mkdisc`.
- `mkdisc` learns to build test discs with what the CD block needs:
  mode 2 (form 1) data tracks with CD-ROM XA subheaders and directory
  records, a file of interleaved sectors with chosen file and channel
  numbers and submodes (form 1 and form 2), subdirectories, and audio
  tracks with a generated test waveform (own data, no music), written
  as .bin/.cue with one file per track. Raw sectors written by mkdisc
  now carry real EDC and parity, so a .bin and the .iso of the same
  disc give the same 2352 bytes.

### 2. The CD block (`runtime/saturn/cdblock.[ch]`, `cdblock_fs.c`)

All state in `SaturnState.cd` (plain data, compared with the rest of
the machine), including the 200-sector buffer. The disc image is a
host device outside the state (`Saturn.disc`, may be NULL = no disc).

**Registers** (16-bit; A-bus CS2): HIRQ 0x05890008 (write: only 0s
clear bits), HIRQ mask 0x0589000C, CR1-CR4 0x05890018-0x05890024,
mirrored every 0x40 bytes up to 0x05890FFF; the data transfer register
DATATRNS at 0x05818000 (16-bit and 32-bit reads and writes stream
words, high word first). The CD block's interrupt output (HIRQ AND
mask, not 0) drives SCU A-bus interrupt 0 (source 16, level 7, vector
0x50); a new rising edge raises it.

**Commands** (written to CR1-CR4; writing CR4 issues the command):
CMOK clears, and the response and CMOK come a fixed time later.
Status byte: WAIT 0x80, data transfer request 0x40, periodic response
0x20, the drive status in bits 3-0 (BUSY 0, PAUSE 1, STANDBY 2, PLAY 3,
SEEK 4, SCAN 5, OPEN 6, NODISC 7, RETRY 8, ERROR 9, FATAL 0xA); REJECT
is 0xFF. The CD report fills the rest (CD flag and repeat count,
CONTROL/ADR, track, index, FAD). Commands:
- 0x00 status, 0x01 hardware info, 0x02 TOC (204 words through
  DATATRNS), 0x03 session info, 0x04 initialize (soft reset of the host
  information, standby time, read speed flag), 0x05 open tray (DCHG,
  EFLS; OPEN), 0x06 end data transfer (words moved; EHST for sector
  transfers).
- 0x10 play (FAD or track/index start and end, play mode: maximum
  repeats, no pickup move, no-change values), 0x11 seek (FAD, track,
  pause = 0xFFFFFF, stop = 0), 0x12 scan.
- 0x20 subcode Q (5 words; R-W: WAIT, there is no R-W data).
- 0x30-0x32 CD device connection and the last buffer written.
- 0x40-0x48 filters: FAD range, subheader conditions (file number,
  channel, submode and coding information masks and values), mode
  (with reverse and initialize), connections (true to a partition,
  false to another filter), reset selector (each reset flag bit).
- 0x50-0x56 buffer size, sectors in a partition, calculate and get the
  actual size in words, sector information, FAD search and its result.
- 0x60-0x67 sector lengths for get and put (2048/2324, 2336, 2340,
  2352), get, delete, get then delete, put (host to buffer as mode 2
  form 1 with a zero header), copy and move through a filter, the copy
  error.
- 0x70-0x75 file system: change directory, read directory (hold file
  information from a file identifier), the held range, file
  information (12 bytes a file through DATATRNS), read file (sets up
  the filter, connects the CD device and plays the file's sectors),
  abort.
- 0xE0/0xE1 disc authentication (see rules), 0xE2 and the MPEG
  commands 0x90-0xAF: REJECT (no MPEG card). Unknown codes: REJECT.
- Commands of the ESEL, EHST, ECPY, EFLS groups set their end flag when
  done, as table 3.2 of the manual says.

**The drive.** States as the manual's table 4.4; reading at double
speed (150 sectors a second) in data areas and normal speed (75) over
audio tracks; seeking, pause, standby after the standby time; play
ranges with repeats (PEND at the end); the buffer full pause (BFUL) and
automatic resume when sectors are freed; CSCT for each sector stored
or dropped; periodic responses (CR registers updated with the
periodic flag, SCDQ set) every drive cycle when no command response is
waiting to be read.

**Sectors** go from the CD device through the connected filter chain
(true output to a partition, false output to the next filter, an
unconnected output drops the sector) into partitions holding up to 200
sectors together; each sector keeps its FAD, file number, channel,
submode and coding information.

**CD audio.** Audio sectors are not stored: their samples go to the
SCSP's EXTS inputs, one stereo sample per SCSP sample (both run at
44.1 kHz), mixed by EFSDL/EFPAN of slots 16 and 17 as step 9 already
does.

### 3. On the Saturn

- `saturn.c`: the CD registers and DATATRNS become a device; the CD
  block runs on the SCSP's sample clock (each drive cycle is a whole
  number of samples), so CD audio and the SCSP stay exactly together;
  CD events become machine events when the CD interrupt could matter,
  and every CD register access brings the block up to the accessing
  CPU's time first. SCU DMA from DATATRNS works (A-bus reads).
- The disc stays inserted while the program runs (`saturn_insert_disc`).
- HLE BIOS (step 5): after booting, the CD block is left as the BIOS
  leaves it (initialized, disc read, drive paused at FAD 150, file
  system not yet used).
- `satview` keeps the disc inserted, so programs can read files and
  play CD audio.

### 4. Tests

- `tests/harness/cd_unit.c` (C, no CPU program): sector building (EDC,
  P/Q parity checked by computing the syndromes, mode 2 headers), the
  .cue reader with several files and pregaps, every command's response
  layout and values, timing of responses, drive cycles and seeks,
  filters (each condition, reverse, chains through false outputs,
  unconnected outputs), partitions, the buffer full pause and resume,
  sector lengths, put/copy/move, FAD search, the file system on discs
  with subdirectories, TOC and session information, subcode Q, play
  ranges and repeats, audio samples into EXTS, the SCU interrupt.
- `tests/cd/*.s`: SH-2 programs booted from our own test discs that
  drive the CD block like a real program: reading files with the CD
  block's file system and with FAD play and filters, polling HIRQ and
  taking the CD interrupt, SCU DMA from DATATRNS, mode 2 channel
  filtering, playing an audio track while the SCSP mixes it (checked as
  sound samples). Interpreted and recompiled (two passes) at Q = 1,
  16, 200.
- The front end check plays a test disc with an audio track headless
  and compares its WAV output.

## Rules decided here (the documents do not say)

- Timing is counted in SCSP samples (44.1 kHz): a command response and
  CMOK come 3 samples (68 µs, inside the manual's 50-70 µs) after CR4
  is written; a drive cycle (one sector, one periodic response, one
  subcode Q update) is 294 samples at double speed and 588 at normal
  speed; when the drive is not reading, the periodic response comes
  every 735 samples (16.7 ms, the manual's value).
- A seek takes 16 drive cycles plus one cycle per 2000 sectors of
  distance; playing starts after the seek. Power on (without the HLE
  BIOS): BUSY, then PAUSE at FAD 150 after 50 drive cycles (TOC read).
- The DATATRNS words of a sector come from the buffer as soon as the
  response is given (DRDY at the response); a transfer of n sectors
  needs no extra time per sector.
- File system commands (change directory, read directory) read the
  directory from the image directly: they take a seek plus one drive
  cycle per directory sector, use no buffer space, and end with EFLS
  and the drive paused at the last sector read.
- Read file sets the filter as the manual's table 6.1 says (FAD range;
  for mode 2 files also the file number) and plays the file from its
  first sector plus the offset to its end; EFLS when the last sector is
  stored.
- Authentication: 0xE0 (disc) answers at once and the disc counts as
  checked; 0xE1 reports 4 (a Saturn disc) for any disc with a Saturn
  IP.BIN, else 0. Our test discs have no security ring; the HLE BIOS
  boots them anyway (as in step 5).
- Hardware info: hardware flag 0 (no MPEG card), version 2, MPEG
  version 0, drive information 0.
- Copy error codes: 0x00 OK, 0x01 error, 0xFF busy.
- Scanning moves the FAD by 10 sectors a drive cycle (backwards for
  reverse), reads nothing and plays no sound.
- Sectors read from the image never have errors (no RETRY or ERROR).
- The tray never opens by itself; "open tray" leaves it open until the
  initialize command closes it.

## Simplifications (each noted so later steps can revisit)

- No MPEG card, no subcode R-W data (WAIT), no multi-session discs.
- No CD-DA emphasis or muting flags, no scan sound.
- Timing of the CD block's own processing beyond the rules above
  (sector copying inside the block, DMA speed of DATATRNS) is not
  modelled: words are available as fast as the host reads them.

## How the checks are proven

New entries in `scripts/breaks.sh`, roughly one per rule: wrong EDC or
parity, a pregap off by one, a wrong status code or report field, CMOK
too early, a drive cycle length, seek time, filter conditions (each
field, reverse, range end), false-output chains, unconnected outputs
not dropping, partition order after delete, buffer full not pausing or
not resuming, sector length offsets, get-then-delete not deleting, put
headers, copy versus move, FAD search rule, file identifiers off by one,
file information layout, play range end and repeats, PEND, track/index
designation, the CD interrupt not raised, EXTS not fed, a changed test
expectation.

## Exit criteria

- All step 1-9 checks still pass.
- Every new test passes, every CD test identically interpreted and
  recompiled at every Q.
- Every deliberate break is caught; the real tree passes; no warnings.
- Nothing committed until Serge says "Commit step 10".

## Result (2026-12-04)

- `scripts/check.sh`: 579 PASS, 0 FAIL, no warnings (554 after step 9).
  New: `cd-unit` (12 groups: sectors, cue sheets, registers, status,
  TOC and subcode Q, play, filters and buffer, file system, mode 2,
  audio, drive, the interrupt through the machine; also clean under
  AddressSanitizer and UBSan), four programs in `tests/cd` (file
  system, CD interrupt with SCU DMA from DATATRNS, mode 2 channel
  filter, CD audio read back through EXTS) run from their .cue,
  interpreted and recompiled in two passes at Q = 1, 16, 200, the
  satview `--wav` CD audio check (every sample matches mkdisc's test
  waveform), and the CD block state after the HLE boot in `disc-unit`.
- Breaks: 49 new step 10 entries in `scripts/breaks.sh`, plus the step 8
  break `v1-end-irq-not-raised`, whose text had gone stale (the step 8
  full run had it as "not applied"; its other 289 were caught). The
  first run caught 48 of 50. The two misses got stronger checks and were
  caught on a re-run: a FAD search with an exact match, and a check that
  every `tests/cd` program the plan names is present.
