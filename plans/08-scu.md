# Step 8: SCU (interrupts, DMA, timers, A-bus, DSP)

Status: started 2026-12-03 (Serge approved step 8).

## Goal

Replace the step 4 stub (interrupt routing only) with the whole SCU:
the full interrupt controller, the three DMA levels (direct and indirect
mode, every start factor), timers 0 and 1, the A-bus interface registers
and A-bus interrupts, and the SCU DSP. As in every step, each test
program must give the same result interpreted and recompiled, and all
earlier tests must still pass with the real SCU in place of the stub.

## Sources used

Sega's public SCU User's Manual (3rd edition, 1996), read on
infochunk.com (English pages, and the Japanese pages where the English
was garbled): chapter 1 (register map), 2.1 DMA, 2.2 interrupts and
timers, 2.3 DSP control, chapter 3 (register details), chapter 4 (DSP
block diagram, instruction list, operand execution, special processing,
instruction details) and the DSP assembler appendix (its sample
programs show how the parallel buses of one instruction combine). No
emulator code. Where the manual is silent, this plan picks a rule and
writes it down under "Rules decided here".

## What gets built

1. **Registers** (`runtime/saturn/scu.[ch]`, all state in
   `SaturnState.scu`, compared like all other state). 32-bit registers
   at 0x05FE0000, mirrored every 256 bytes; byte and word writes change
   only their bytes (as in step 4).
   - DMA, per level L at 0x20 * L: DxR, DxW (bits 26-0, read/write),
     DxC (level 0: bits 19-0, levels 1-2: bits 11-0; write only, reads
     0), DxAD (bit 8 read add, bits 2-0 write add; reset 0x101), DxEN
     (bit 8 enable; bit 0 GO is not stored), DxMD (bit 24 mode, bit 16
     RUP, bit 8 WUP, bits 2-0 start factor; reset 7). While a level is
     running, writes to its registers are for the next transfer, and a
     start waits for the end (plans/23; first they were ignored).
   - DSP ports 0x80-0x8C (below), timers 0x90 (T0C, bits 9-0), 0x94
     (T1S, bits 8-0), 0x98 (T1MD: bit 8 mode, bit 0 TENB), IMS 0xA0
     (bits 15, 13-0; reset 0xBFFF), IST 0xA4, AIACK 0xA8 (bit 0), ASR0
     0xB0, ASR1 0xB4 (bits as in figures 3.24/3.25), AREF 0xB8 (bits 4-0,
     reset 0x10), RSEL 0xC4 (bit 0), VER 0xC8 (read only, 4). Registers
     the manual calls unused keep plain storage, as in step 4.
2. **Interrupt controller.** As in step 4 (levels and vectors of table
   2.1, the highest unmasked pending source drives the master's IRL
   lines, the lower bit wins a tie, an accepted source stops driving the
   lines until raised again, IST bits stay until a 0 is written), plus:
   - A-bus (external) interrupts 0-15 (IST bits 16-31) are masked
     together by IMS bit 15 and need AIACK = 1: when the master accepts
     one, AIACK becomes 0 and no A-bus interrupt drives the lines until
     the program writes AIACK = 1 again (figure 3.23). Nothing on our
     A-bus raises them yet; `saturn_raise` lets later devices and the
     unit test do it.
   - New sources: timer 0 (bit 3), timer 1 (bit 4), DSP end (bit 5),
     DMA ends (bits 11, 10, 9 for levels 0, 1, 2), DMA illegal (bit 12).
3. **Timers** (driven by the VDP2 timing of step 6, or by the step 4
   blanking stand-in when a test uses it):
   - Timer 0 is a counter cleared at V-blank OUT and incremented at each
     H-blank IN. When it equals T0C (also right after the clear, for
     T0C = 0) the timer 0 interrupt is raised.
   - Timer 1 is loaded from T1S at an H-blank IN when it is not running
     (T1S = 0 counts as 512), counts down once every 4 CPU cycles (7 MHz)
     and raises the timer 1 interrupt when it reaches 0. With T1MD bit 8
     = 1 it is only loaded at the H-blank IN where timer 0 matched.
   - TENB = 0 stops both timer interrupts and timer 1 (timer 0 still
     counts lines). Clearing TENB stops a running timer 1.
4. **DMA** (`runtime/saturn/scu_dma.c`, through the Saturn bus so every
   device and the code-change watch of step 5 see the writes):
   - Start: DxEN bit 8 set, and either GO written with start factor 7,
     or the selected factor happening: V-blank IN, V-blank OUT, H-blank
     IN, timer 0, timer 1, sound request (no source until step 9),
     sprite draw end. A factor that arrives while the level is still
     running is ignored.
   - Direct mode: DxC bytes (0 means the largest: 1 MB for level 0,
     4 KB for levels 1-2) from DxR to DxW.
   - Indirect mode: DxW points to a table in high work RAM of three
     longwords per transfer: byte count, write address, read address
     (figure 2.8). Bit 27 of the read address marks the last entry (the
     manual's example adds 0x08000000); bit 31 is accepted the same way,
     both being outside the 27-bit address.
   - Read add (DxRA): 1 = the read address moves on 4 bytes per
     longword, 0 = the same longword is read again (an A-bus FIFO).
   - Write add (DxWA, table 3.3: 0, 2, 4, ... 128 bytes): to the B-bus
     (sound, SCSP, VDP1, VDP2) data is written as 16-bit units and the
     write address moves on by the add value after each unit (figures
     3.6-3.8); elsewhere it is written as longwords, moving on 4 bytes
     unless the add value is 0. A transfer whose start or end is not on
     a longword (B-bus: word) boundary uses byte accesses for the odd
     bytes (figure 2.1).
   - RUP/WUP = 1: DxR/DxW keep the address after the transfer (figure
     2.7); in indirect mode WUP = 1 leaves DxW after the end entry, so
     the next start runs the following table (figure 2.9).
   - Allowed (figure 2.2): high work RAM <-> A-bus, high work RAM <->
     B-bus, A-bus <-> B-bus. Not allowed, giving the DMA illegal
     interrupt and no transfer: low work RAM and any other area, both
     ends on the same bus, writing to the A-bus, reading from VDP2, an
     indirect table outside high work RAM.
   - End: the level's DMA end interrupt when the transfer time has
     passed (below).
5. **DSP** (`runtime/saturn/scu_dsp.c`): 256 x 32-bit program RAM, four
   64 x 32-bit data RAMs, CT0-3, RX, RY, P (PH:PL, 48 bits), A (ACH:ACL,
   48 bits), LOP (12 bits), TOP (8 bits), RA0, WA0 (longword addresses),
   PC, flags S Z C V T0 E.
   - Control from the CPU (section 2.3, 3.3): PPAF write with EX = 0
     and LE = 1 loads P7-0 into PC; PPD writes program RAM at PC and
     moves PC on; PDA sets the data RAM address (RAM 7-6, address 5-0),
     PDD reads/writes it and moves the address on; EX = 1 starts the
     program (after an LE load in the same write), EX = 0 stops it; ES =
     1 while stopped runs one instruction. Reading PPAF clears V and E.
     PPD and PDA writes are ignored while the program runs.
   - Instructions (4.5): operation (ALU: NOP AND OR XOR ADD SUB AD2 SR
     RR SL RL RL8; X bus: MOV [s],X, MOV MUL,P, MOV [s],P; Y bus: MOV
     [s],Y, CLR A, MOV ALU,A, MOV [s],A; D1 bus: MOV SImm,[d], MOV
     [s],[d] with ALL/ALH), MVI (unconditional 25-bit, conditional 19-bit,
     MVI to PC saves the return address in TOP), DMA and DMAH (both
     directions, immediate or [s] count, add modes, data RAM or program
     RAM), JMP (all conditions), BTM, LPS, END, ENDI.
   - The parts of one operation instruction work in parallel (as the
     assembler samples show: `AD2 MOV MUL,P MOV ALU,A`): every bus reads
     the registers as they were before the instruction, the multiplier
     uses the old RX and RY, MOV ALU,A and ALL/ALH take this
     instruction's ALU result, then all writes happen.
   - A change of PC (JMP taken, BTM looping, MVI to PC) takes effect
     after the next instruction, which is always run (figures 4.2-4.4).
   - LPS runs the next instruction LOP + 1 times (4.4).
   - ENDI sets E and raises the DSP end interrupt; END only stops.
6. **A-bus interface**: ASR0/ASR1/AREF/RSEL stored and read back; wait
   states are not timed (see Simplifications).
7. **Tests**:
   - `tests/harness/scu_unit.c` (C, no CPU program): register widths,
     masks, write-only reads, reset values; interrupt priority, A-bus
     mask and AIACK; timer 0 and timer 1 at exact cycles (both T1MD
     modes, T1S = 0, TENB, a T1S longer than a line); DMA direct with
     every write add value to VDP2 VRAM, unaligned ends, read add 0,
     count 0, RUP/WUP updates, every start factor, the illegal cases,
     the end interrupt time, writes and a start while running, indirect
     mode with WUP 0 and 1 and both end bits; DSP: every ALU operation
     with its flags, the bus moves and CT increments, MVI conditions,
     JMP and its delay slot, BTM, LPS, subroutine through MVI PC, DMA
     and DMAH both ways with add modes and program RAM, T0, END/ENDI,
     PPAF reads clearing V and E, ES single steps, forced stop, and
     the assembler's sample programs 1 and 2b with their known results.
   - `tests/scu/*.s` SH-2 programs on the Saturn machine, each with
     EXPECT lines worked out by hand, interpreted and recompiled at
     Q = 1, 16, 200: DMA started by the CPU and by V-blank IN with end
     interrupts, indirect DMA, timer 0/1 interrupts counting lines and
     reading the line counter, a DSP program loaded through PPD that
     DMAs from work RAM, computes and DMAs back, ending with the DSP end
     interrupt, and DMA illegal.
   - The step 4 memory map checks that used DMA registers as plain
     storage are updated for the real register widths.

## Rules decided here (the manual does not say)

- Timing. A DMA moves all its data the moment it starts (like the VDP1
  drawing of step 7); its end interrupt comes 8 cycles plus 4 cycles
  per longword of data later (plus 12 cycles per table entry in
  indirect mode). The DSP runs one instruction every 2 cycles (14 MHz),
  along with the CPUs (changed in step 20; before, a program ran to its
  end the moment it was started). A DSP DMA moves its data at once and
  keeps T0 at 1 for one instruction per longword; a second DSP DMA
  waits for the first.
- DSP DMA (changed in step 20 to what YabauseUT measured on a real
  machine). Writes move the address by 2^code bytes (code 0: none) after
  each longword, on the B-bus after each 16-bit half. Reads move it by 4
  if bit 1 of the code is set, else not; the B-bus reads on in any case.
  RA0/WA0 end one longword past the last one moved. A DMA into program
  RAM is stored where the next MVI to PC points. A count of 0 is 256.
- 32-bit ALU operations (AND OR XOR ADD SUB SR RR SL RL RL8) give ACH
  unchanged as the high 16 bits of their 48-bit result; ADD/SUB set C
  from bit 32 and V from signed 32-bit overflow; AD2 is 48-bit (C from
  bit 48, V from signed 48-bit overflow); AND OR XOR clear C; ADD SUB AD2 set or clear V,
  and a CPU read of PPAF clears V (and E). A D1 or MVI write to PL leaves
  PH unchanged. With ALU NOP the ALU result is A unchanged.
- In one instruction, a D1 write to CTx wins over the increment of CTx
  by an X/Y/D1 MCx access.
- DSP pause (EP/PR): modelled since step 20.

## Simplifications (each noted so later steps can revisit)

- DMA data moves at its start, not spread over the transfer time, and
  priorities between levels running together are not modelled. DSTA
  (0x7C) and DSTP (0x60), which this edition of the manual lists as
  unused, are plain storage (so DSTA reads 0: no DMA busy).
- A-bus wait states, burst modes and refresh are stored, not timed.
- The DSP is brought up to date when a CPU touches its ports, when it
  ends and at least every slice of instructions, so a CPU write may be
  seen by its DMA a little early or late.
- Timer 0 counts our VDP2 lines: V-blank OUT is at the start of line 0
  (step 6), so T0C = 1 matches during line 0 rather than just before it.

## How the checks are proven

New entries in `scripts/breaks.sh`, each in a scratch copy, roughly one
per rule: A-bus interrupts ignoring AIACK, timer 0 not cleared at
V-blank OUT, timer 1 counting every 2 cycles, T1S 0 not 512, T1MD
ignored, DxC mask wrong, read add 0 ignored, B-bus write add ignored,
RUP not updating, indirect end bit missed, indirect WUP ignored,
same-bus DMA allowed, DMA end interrupt not raised, factor-started DMA
not started, DSP: each ALU op family wrong, flags wrong, CT increment
missing, MVI condition inverted, no delay slot, LPS count off by one,
TOP not saved, DMAH updating RA0, ENDI not raising, PPAF read not
clearing V, a changed EXPECT line.

## Exit criteria

- All step 1-7 checks still pass with the real SCU.
- The SCU unit test and every `tests/scu` program pass, identically
  interpreted and recompiled at every Q.
- Every deliberate break is caught; the real tree passes; no warnings.
- Nothing committed until Serge says "Commit step 8".

## Result (2026-12-03)

- `scripts/check.sh`: 467 PASS, 0 FAIL, no warnings (452 before this
  step). New: `scu-unit` (9 groups: registers, interrupts, timers, DMA,
  start factors, indirect DMA, DSP ALU, DSP flow, DSP DMA), and three
  programs in `tests/scu` (timers, DMA, DSP), each run interpreted and
  recompiled at Q = 1, 16, 200 with hand-worked EXPECT lines. The step 4
  checks were updated for the 27-bit DMA address registers and AIACK.
- Breaks: 39 new step 8 entries in `scripts/breaks.sh` (290 in all). The
  first run caught 38 of 39. The miss, "DSP multiply unsigned", showed
  that -2 x 2^30 has the same low 48 bits either way; the test now uses
  -3 x 5, and the break is caught.
- Rules decided here are listed above under "Rules decided here".
