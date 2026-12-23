# Step 9: Sound (SCSP and the 68000)

Status: started 2026-12-04 (Serge approved step 9).

## Goal

Make the Saturn's sound block work: the 512 KB sound RAM, the SCSP
(registers, 32 slots of PCM and FM sound, envelopes, LFOs, the mixer,
the effect DSP, timers, interrupts, its small DMA) and the MC68EC000
sound CPU, run in an interpreter. Sound comes out of the SDL3 front end.
As in every step, every SH-2 test program must give the same result
interpreted and recompiled, and the sound tests compare the output
samples as numbers, never by ear.

## Sources used

- Sega's SCSP User's Manual, read in two editions: the English pages on
  infochunk.com (hard/scsp, the 1997 edition) and the original English
  edition ST-077-R2-052594 (1994), which also gives MIEMP and the RBL /
  RBP ring buffer registers. Plus Sega's "SCSP / DSP Assembler User's
  Manual" (infochunk.com, sndt/tool/dasm), which says how the DSP's
  shift modes and the ADREG/FREG latches work.
- Motorola's M68000 Programmer's Reference Manual (M68000PRM) for every
  instruction, and the M68000 User's Manual (MC68000UM), section 8, for
  the clock counts of every instruction and exception, and section 6
  for exception processing and stack frames.
- Sega's manuals do not give the envelope step timing, the DSP's
  instruction bit layout or how the DSP pipeline reads memory. For those
  (and only those) this plan uses Neill Corlett's notes on the Yamaha
  AICA (the SCSP's successor in the Dreamcast), a text document of
  measurements on the real chip (mirrored in
  github.com/Senryoku/dreamcast-docs, AICA/DOCS/myaica.txt), adapted to
  the SCSP's field widths that Sega's DSP diagram (figure 5.1) shows.
  Where these notes disagree with a Sega manual, the Sega manual wins
  (example: the ADREG latch, under "DSP" below). No emulator code.
- Where nothing says, this plan picks a rule and writes it down under
  "Rules decided here".

## What gets built

### 1. The 68000 interpreter (`runtime/m68k/m68k.[ch]`)

- The whole MC68000 instruction set, every addressing mode and size,
  with flags exactly as the Programmer's Reference Manual says
  (including the undefined-looking ones the manual does define: N and Z
  of DIVU/DIVS overflow, V of ASL, X untouched by MOVE, BCD flags).
- Exceptions: reset (SSP and PC from 0 and 4), address error (odd
  word/long access or odd jump target, 7-word frame), illegal
  instruction, line A and line F, privilege violation, trace, TRAP #n,
  TRAPV, CHK, divide by zero, interrupts (autovector, levels 1-7, level
  7 taken on its rising edge whatever the mask), double address error
  halting the CPU, STOP and its wake-up.
- Clock counts from the User's Manual tables (section 8): every
  instruction's base time plus the effective address time, MULU/MULS by
  the 38+2n rule, shifts 2 cycles per bit, DBcc, Bcc taken/not taken,
  MOVEM per register, exceptions (interrupt 44, TRAP 34, ...). DIVU and
  DIVS use the manual's largest value (140 and 158) and the divide by
  zero time; a divide that overflows takes the same time.
- All state in a plain struct (registers, both stack pointers, SR,
  cycles, stopped/halted, the level 7 edge); memory through callbacks,
  so the struct can be compared with memcmp like the rest of the
  machine.
- The 68000 is not recompiled in this step (the overall plan leaves a
  68000 front end for later, if it is ever worth it).

### 2. A small 68000 assembler (`tools/m68kasm`)

Like `tools/sh2asm`: Motorola syntax (`move.w d0,(a1)+`, `#imm`,
`(d16,an)`, `(d8,an,xn.w)`, `abs.w`/`abs.l`, `(d16,pc)`, labels,
`.org`, `.byte/.word/.long`, `.space`, `.align`, `.equ`, expressions),
every instruction of the 68000. Used for the 68000 test programs and for
the sound programs that the SH-2 tests load into sound RAM. Tests check
that it rejects bad input, and that its encodings match the opcode
tables of the Programmer's Reference Manual (worked out by hand for one
form of every instruction).

### 3. The sound block on the Saturn (`runtime/saturn/scsp.[ch]`, `scsp_slot.c`, `scsp_dsp.c`, `sound.c`)

All state in `SaturnState.snd` (68000, SCSP registers and everything
inside the chip), compared with the rest of the machine.

**Time.** The SCSP makes one stereo sample every 1/44100 s; the 68000
runs at 11.2896 MHz, exactly 256 clocks per sample. Machine time is
master SH-2 cycles, so the length of a sample in master cycles depends
on the master clock (SMPC: 320 or 352 dots; NTSC or PAL):
26,874,100 Hz / 28,636,360 Hz (NTSC) and 26,687,500 Hz / 28,437,500 Hz
(PAL). Sample boundaries are kept exactly (a remainder carried from
sample to sample), so nothing drifts. The sound block is brought up to
master time t (`snd_sync` in saturn.c, `sound_catch_up` and
`sound_boundary` in sound.c): the 68000 runs in step with the master
(its clock position inside a sample is proportional to the master's),
and each time a sample boundary passes, the SCSP makes that sample
(slots, DSP, mixer), counts its timers and updates its interrupts.
Every main-CPU (or SCU DMA) access to the sound area first brings the
sound block up to the accessing CPU's time, and the machine syncs it at
every machine event.

**Memory map.** Main side (as in step 4): sound RAM at 0x05A00000
(512 KB, mirrored up to 0x05AFFFFF), SCSP registers at 0x05B00000
(mirrored every 4 KB up to 0x05BFFFFF); long accesses are two word
accesses, high half first. 68000 side: sound RAM at 0x000000 (mirrored
up to 0x0FFFFF), registers at 0x100000-0x100FFF (mirrored up to
0x1FFFFF); address bits 23-21 are ignored. Unused register words read 0.

**Starting the sound CPU.** At power on the 68000 is held in reset.
SMPC SNDON releases it: it reads SSP and PC from sound RAM 0 and 4 (40
clocks) and runs. SNDOFF holds it in reset again. The SCSP itself
always runs, so the main CPU can play sounds without the 68000.

**Registers** (16-bit, both CPUs; byte writes change only their byte),
as the manual's tables 4.2-4.7:
- 32 slots of 0x20 bytes (0x18-0x1F unused): KYONEX (write only),
  KYONB, SBCTL, SSCTL, LPCTL, PCM8B, SA, LSA, LEA, D2R, D1R, EGHOLD, AR,
  LPSLNK, KRS, DL, RR, STWINH, SDIR, TL, MDL, MDXSL, MDYSL, OCT, FNS,
  LFORE, LFOF, PLFOWS, PLFOS, ALFOWS, ALFOS, ISEL, IMXL, DISDL, DIPAN,
  EFSDL, EFPAN.
- Common: 0x400 MEM4MB, DAC18B, MVOL (write only; VER reads 0); 0x402
  RBL (bits 8-7), RBP (bits 6-0) (write only); 0x404 MIDI status
  (MOFULL 12, MOEMP 11, MIOVF 10, MIFULL 9, MIEMP 8) and MIBUF; 0x406
  MOBUF; 0x408 MSLC (bits 15-11, write only) and CA (bits 10-7); 0x412-
  0x416 DMA (DMEA, DRGA, DTLG write only; DGATE, DDIR, DEXE read/write);
  0x418-0x41C timers (TxCTL bits 10-8, TIMx bits 7-0, write only);
  0x41E SCIEB, 0x420 SCIPD, 0x422 SCIRE, 0x424-0x428 SCILV0-2, 0x42A
  MCIEB, 0x42C MCIPD, 0x42E MCIRE.
- 0x600-0x67F the sound stack (SOUS, two generations of 32 words);
  0x700-0x77F COEF (13 bits in bits 15-3), 0x780-0x7BF MADRS, 0x800-
  0xBFF the DSP program (128 steps of 4 words), 0xC00-0xDFF TEMP,
  0xE00-0xE7F MEMS, 0xE80-0xEBF MIXS, 0xEC0-0xEDF EFREG, 0xEE0-0xEE3
  EXTS (24/20-bit values split as in table 4.7).

**Interrupts** (manual 4.2.12, table 4.31): bits 0-2 external (never
raised here), 3 MIDI in, 4 DMA end, 5 CPU (written by software), 6-8
timers A-C, 9 MIDI out empty, 10 every sample.
- SCIPD/MCIPD bits are set by their cause whatever SCIEB/MCIEB say;
  writing 1 to SCIRE/MCIRE bits clears them; writing 1 to bit 5 of
  SCIPD/MCIPD sets it (0 does nothing).
- The 68000's interrupt level is the highest SCILV level among the
  pending enabled bits (bits 0-6 have their own level bits, bits 7-10
  share bit 7 of SCILV0-2), autovectored; it stays until cleared.
- The SCU's sound request (SCU source 6, and DMA start factor 5) is
  raised when the SCSP's main interrupt output turns on: (MCIPD &
  MCIEB) goes from 0 to not 0.

**Timers A, B, C.** Writing TIMx loads the 8-bit count and restarts
its prescaler; the count goes up once every 2^TxCTL samples; when it
becomes 0xFF its interrupt bit is set; it then goes on from 0x00. So
TIMx = 0xFE with TxCTL = 0 interrupts one sample later and 0x00 after
255 x 2^TxCTL samples, as table 4.30 says.

**SCSP DMA** (4.2.13): DEXE = 1 starts a transfer of DTLG words between
sound RAM at DMEA and the registers at DRGA (DDIR 0: RAM to registers,
1: registers to RAM; DGATE: write zeros instead). It moves at once;
DEXE clears and the DMA end bit is set at the next sample boundary.

**Slots** (one sample, slots 0 to 31 in order):
- Pitch: phase step = (0x400 + FNS) << (OCT + 8) in 1/2^18 of a sample
  (OCT is -8..+7), which gives the cents of table 4.13 (FNS 0x03D is
  +100 cents). The PLFO adds step x PLFO / 128 x 2^(PLFOS-9), so full
  depth moves the pitch by 1/256 ... 1/4 of itself (PLFOS 1..7), which
  is the ±7 ... ±494 cents of table 4.24 (494 is the downward side of
  -1/4).
- Waveform: SA is a byte address; PCM8B selects 8-bit (shifted up to 16
  bits) or 16-bit big-endian samples; SSCTL 1 reads noise, 2 zero;
  SBCTL bit 0 inverts bits 14-0 and bit 1 the sign bit. LSA and LEA
  count samples from SA. Two samples are read and interpolated linearly
  (first-order interpolation, section 2.2).
- Loops (figure 4.4): off: when the position reaches LEA the slot
  stops; normal: from LEA back to LSA (LSA and LEA hold the same
  sample, so the jump is LEA - LSA); reverse: after reaching LSA once,
  plays from LEA down to LSA, again and again; alternative: forward to
  LEA, back to LSA, forward again.
- FM: the modulation input is (X + Y) / 2 from the sound stack, scaled
  by MDL (0-4: none, 5-F: ±32 ... ±32768 samples at full scale, table
  4.10), wrapped to less than 1024 samples (the clipping of figure
  4.35), added to the read position (taken off it when playing
  backwards). Which stack word MDXSL/MDYSL select follows the pipeline
  of figures 4.24-4.25: the stack is a ring of 64 words; slot s writes
  word (32n + s) mod 64 six slot times after it starts, slot c reads
  word (32n + c + MDXSL) mod 64 one slot time after it starts. This
  gives table 4.16 (latest and past samples for every carrier and
  modulator). STWINH stops the slot writing.
- Level: attenuation = EG + TL x 8 + ALFO (log units: 0x80 is 6 dB, so
  TL bit 4 halves the wave as in figure 4.44, TL 0xFF is -95.6 dB);
  converted with exact powers of two (table 4.18 lists 2^-1/2, 2^-1/4,
  2^-1/8, 2^-1/16 for TL bits 3-0). SDIR = 1 bypasses EG, TL and ALFO.
- Envelope (4.2.2): 10-bit attenuation, 0 = loudest. States attack,
  decay 1, decay 2, release. Step timing and sizes, the key rate scaling
  (KRS 0xF = off) and the attack start level come from the AICA notes
  (see "Rules decided here"). Decay 1 ends when the top 5 bits reach DL.
  EGHOLD keeps the output at 0 during the attack (whose length still
  follows AR). LPSLNK holds the change to decay 1 until the read
  position has reached the loop start (figures 4.9-4.11).
- Key on/off (figure 4.2): writing KYONEX = 1 in any slot keys on every
  slot whose KYONB is 1 and that is silent or releasing, and keys off
  every slot whose KYONB is 0.
- LFO (4.2.6): per slot, 256 steps a period; the period comes from LFOF
  (table 4.14, 0.17 Hz ... 172.3 Hz); waveforms saw, square, triangle,
  noise for amplitude (0 .. 255, added as up to 0.4 ... 24 dB by ALFOS,
  table 4.17) and pitch (-128 .. 127); LFORE = 1 holds the LFO at its
  start.
- Slot output goes to the sound stack, to the direct mix (DISDL, DIPAN:
  -6 dB per DISDL step below 7, -3 dB per pan step, tables 4.20, 4.21)
  and to the DSP input MIXS[ISEL] (IMXL, table 4.19), where a full-scale
  16-bit sample is bits 19-4 of the 20-bit MIXS.
- CA (4.2.8) shows the read position of slot MSLC in units of 4096
  samples.

**DSP** (chapter 5, the assembler manual and the AICA notes): 128
steps run every sample; 64 COEF, 32 MADRS, 128 TEMP (a ring that moves
by one every sample), 32 MEMS, 16 MIXS, 2 EXTS (zero until the CD block
of step 10), 16 EFREG. Instruction fields (60 bits, as Sega's
specification says): word 0 TRA (14-8), TWT (7), TWA (6-0); word 1 XSEL
(15), YSEL (14-13), IRA (11-6), IWT (5), IWA (4-0); word 2 TABLE (15),
MWT (14), MRD (13), EWT (12), EWA (11-8), ADRL (7), FRCL (6), SHFT
(5-4), YRL (3), NEGB (2), ZERO (1), BSEL (0); word 3 NOFL (15), CRA
(14-9), MASA (6-2), ADREB (1), NXADR (0). Each step: input select,
B select (TEMP or ACC, negate, zero), X select (TEMP or INPUTS), Y
select (FRC, COEF, YREG bits 23-11, YREG bits 15-4), shift of the last
result (x1 or x2, saturated or cut: the assembler manual's S1/S2/S3),
ACC = (X x Y) >> 12 + B (26 bits), TEMP write, FRC latch, ring buffer
memory read/write (MADRS + MDEC_CT + ADRS + NXADR, masked to the RBL
size, plus RBP x 4096 words; 16-bit float format unless NOFL), ADRS
latch (S3: shifter bits 23-12; otherwise INPUTS bits 23-16, as the
assembler manual's store modes say), EFREG write.

**Mixer** (4.2.7): direct sum + EFREG 0-15 and EXTS 0-1 with EFSDL /
EFPAN of slots 0-17 (table 4.24); then MVOL (0 = silent, 0xF = 0 dB,
3 dB a step); clipped to 16 bits.

### 4. On the Saturn

- `saturn.c`: the sound area becomes a device (sync before access);
  SMPC SNDON/SNDOFF start and stop the 68000; the SCU sound request and
  its DMA start factor are wired; sound events (sample boundaries while
  the main interrupt could turn on) become machine events, so the
  master stops at them.
- Output samples go to a host callback outside the compared state; the
  state keeps the count and the last sample.
- `satview`: SDL3 audio stream (44.1 kHz stereo 16-bit) fed every
  frame; `--wav FILE` writes the sound of a run to a file (used by the
  check, headless with SDL's dummy audio driver).

### 5. Tests

- `tests/m68k/*.s` (68000 programs with EXPECT lines for registers,
  flags, memory and the clock count, worked out by hand from the two
  Motorola manuals), run by `tests/harness/m68ktest.c` on plain RAM:
  every instruction group, every addressing mode, every exception and
  stack frame, interrupts, STOP, the clock counts.
- `tests/asm_errors_68k/`: input m68kasm must reject; an encoding table
  check (`m68kasm --selftest`-style list of instruction / expected
  words taken from the manual's opcode pages).
- `tests/harness/scsp_unit.c` (C, no CPU program): register widths and
  read-back, key on/off, every loop mode, 8/16-bit, SBCTL, noise/zero,
  pitch steps at several OCT/FNS, linear interpolation, envelope steps
  and timing at several rates incl. KRS, DL, EGHOLD, LPSLNK, TL, SDIR,
  pan and send levels, MIXS, FM with the stack ring (latest and past,
  table 4.16), LFO periods and waveforms, timers at exact samples,
  interrupts and levels, SCSP DMA, DSP: each field of an instruction,
  shifts and saturation, float conversion, ring buffer addresses, the
  assembler manual's delay sample program.
- `tests/sound/*.s`: SH-2 programs on the Saturn machine, each with a
  68000 program (`; M68K file.s68 ADDRESS`): the SH-2 loads it into
  sound RAM, starts the 68000 with SNDON, they talk through sound RAM
  and interrupts (68000 timer interrupts, the SCU sound request, SCU
  DMA started by it), and a "; SOUND" line checks output samples: given
  sample values worked out by hand, and a reference file of all samples
  (checked in after looking at its values, like the reference pictures).
  Interpreted and recompiled at Q = 1, 16, 200, as before.
- The front end check plays a test disc headless and compares its WAV
  output with the reference.

## Rules decided here (the manuals do not say)

- Time: sample boundaries in master cycles from the clock rates above;
  the 68000 has no wait states (each bus access 4 clocks), whatever the
  SCSP, the DSP, DMA or the main CPU do with sound RAM (section 3.2
  describes contention but not its timing).
- A main-CPU byte access to the sound area works like a 68000 byte
  access (the manual forbids it and does not say what happens).
- Write-only registers read 0 (manual 4.2). MIDI has nothing connected:
  MIBUF reads 0, input empty, output always empty (MOEMP = 1), so the
  MIDI out interrupt bit is set every sample.
- MEM4MB = 0 (1 Mbit memory) is not modelled; memory is always 512 KB.
- TAS works as in the 68000 manual (Sega forbids it in the sound CPU
  because its read-modify-write cycle fails on this bus; how it fails is
  not documented). RESET restarts the 68000 (plans/23).
- Envelope (from the AICA notes): effective rate = 2 x RATE if KRS =
  0xF, else 2 x (KRS + OCT + RATE) + FNS bit 9, kept within 0..0x3C;
  RATE 0 never changes the level. A global sample counter decides when
  steps happen: below rate 0x30 a step comes every 2^(13 - rate/4)
  samples with the usual 8-phase pattern for the two low bits (so rate
  2 is 8192, 4096, 4096 samples); from 0x30 every 2 samples. Attack
  subtracts (level >> N) + 1, decay adds 1, 2, 4 or 8, with N and the
  step sizes from the notes' tables. Key on starts the attack at 0x280.
  A level above 0x3BF ends the sound (the slot becomes silent at 0x3FF).
- Interpolation uses 12 bits of the position's fraction.
- Noise (slot noise and LFO noise) comes from one 32-bit linear
  feedback shift register stepped once per sample.
- The LFO period table is the AICA notes' (it matches every frequency of
  Sega's table 4.14 within 1 %, once its entries for 0x09 and 0x0A,
  swapped in the notes, are put back in order).
- DSP memory reads: the word read by MRD in step i is what an IWT in
  step i + 2 or later stores (converted with the NOFL of the MRD step).
  MRD/MWT work on every step.
- MVOL is 3 dB per step; DAC18B is ignored (the output is 16 bits).
- SCSP DMA moves at once and ends at the next sample boundary.
- The CPU's view of SOUS shows only words already written (the last few
  slots' words are written early in the next sample, as in the
  pipeline).

### Decided while building (the manuals do not say, or say it loosely)

68000:
- DIVU/DIVS overflow: N = 1, V = 1, Z = 0, C = 0, the register is not
  changed. Divide by zero: C = 0, the other flags are kept.
- ABCD, SBCD, NBCD: N is bit 7 of the result and V is 0 (the manual calls
  them undefined); Z is only cleared, as the manual says.
  With digits above 9 the adjustment is the same arithmetic: 6 is added
  when the low digits sum above 9, and 0x60 (with carry) when the result
  is then above 0x99.
- CHK: N tells which bound failed; Z, V and C are kept.
- Address error: the PC in the frame is the instruction's address + 2.
- An odd address in an exception vector halts the CPU, like a double
  address error.

SCSP:
- Main interrupt output: a main-CPU write is seen at once; a 68000 write
  or one by the SCSP DMA is seen at the next sample boundary (the
  edge, and with it the SCU sound request, happens there).
- DMA: DTLG counts bytes (DTLG / 2 words); the words go through the
  normal register write (masks, key on).
- Inside a sample each slot reads its sample, moves its position, steps
  its envelope and then applies the level. The word it writes to the
  sound stack is that output (after EG, TL and ALFO; raw with SDIR).
- FM: the offset is cut to less than 1024 samples (remainder of the
  division, sign kept), added to the position (taken off when playing
  backwards), then wrapped into the loop once the slot is looping and
  has reached LSA. The interpolation partner is always the next sample
  in memory.
- Loops: LEA <= LSA holds the position at LSA. In reverse mode LEA is
  played once, as the target of the first jump; in alternate mode each
  turning point is played once.
- LFO: shapes from Sega's figures 4.13-4.16 (amplitude: saw, square,
  triangle, noise, 0 = no attenuation at the start); the pitch LFO is
  127 minus the same shape. Pitch depth by Sega's table: step x PLFO >>
  (16 - PLFOS) (the AICA notes' 1/512 steps are not used).
- SSCTL 1 reads the low 16 bits of the noise register, without
  interpolation.
- A timer reloaded with n interrupts after 255 - n counts and every 256
  counts after that (it goes on from 0x00).
- MIXS sums saturate at 20 bits. MDEC_CT goes down by one after the DSP
  of every sample.
- Sample boundaries are machine events (the master stops there) only
  while the 68000 runs or MCIEB is not 0, and, for a CPU waiting at an
  interrupt mask, only if the SCU sound request or a DMA waiting for it
  could matter. Every access to the sound area brings the sound block up
  to the accessing CPU's time first.

## Simplifications (each noted so later steps can revisit)

- No bus contention timing in the sound block (see above).
- DIVU/DIVS always take the manual's largest clock count.
- The DSP's EXTS inputs (CD audio) are zero until step 10.
- MIDI is not connected.
- satview paces the machine by the picture and feeds the sound to SDL
  after every frame; if more than a quarter of a second is waiting, a
  frame's sound is dropped instead of letting it lag.

## How the checks are proven

New entries in `scripts/breaks.sh`, roughly one per rule: 68000 flag
mistakes (one per instruction family: ADD/SUB X and V, CMP, shifts, BCD,
MUL/DIV), each addressing mode off by one, predecrement by 1 for A7
bytes, a wrong exception vector or frame, interrupt mask ignored, wrong
clock counts (EA time, MOVEM, shifts, Bcc), the assembler encoding of a
few instructions; SCSP: key on ignored for released slots, a loop mode
wrong, PCM8 not shifted, SBCTL ignored, pitch off by an octave,
interpolation off, an envelope rate or step wrong, DL compare wrong, TL
scale, pan side, timer off by one, interrupt level wrong, SCU sound
request not raised, DMA direction, DSP field and shift mistakes, float
conversion, the stack ring index, a changed reference sample.

## Exit criteria

- All step 1-8 checks still pass.
- Every new test passes, every sound test identically interpreted and
  recompiled at every Q; output samples match the hand-worked values
  and the reference files.
- Every deliberate break is caught; the real tree passes; no warnings.
- Nothing committed until Serge says "Commit step 9".

## Result (2026-12-04)

- `scripts/check.sh`: 554 PASS, 0 FAIL, no warnings (467 after step 8).
  New: the 68000 assembler encodings and error cases, the programs in
  `tests/m68k` (registers, flags, clocks, exceptions), `scsp-unit`
  (12 groups: registers, keys, wave, loops, envelope, mixer, FM, LFO,
  timers, DMA, DSP, machine), four programs in `tests/sound` run
  interpreted and recompiled at Q = 1, 16, 200 with hand-worked SOUND
  and EXPECT lines and `ref/*.wav`, and the satview `--wav` beep.
- Breaks: 82 new step 9 entries in `scripts/breaks.sh` (372 in all).
  The first run caught 72 of 82. Each miss got a stronger test, and a
  re-run of the 10 caught all of them:
  - addx with Z clear before, roxl with X clear, abcd on a non-decimal
    digit, divide by zero with C set before (flags only partly checked);
  - a word index register with high bits set, a word read from abs.l
    and a shift count in `jumps.s` (clocks);
  - an address error while stacking an address error (`fault_addr`
    added to the 68000 EXPECT keys);
  - the 8K-word DSP ring at an address where bit 12 matters;
  - `tests/sound/pollram.s`: the SH-2 polls sound RAM while the 68000
    runs, so every access must first bring the 68000 up to date.
