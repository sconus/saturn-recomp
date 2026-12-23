# Step 18: reference numbers and where they come from

Collected 2026-12-06 for plans/18-accuracy.md. "SH7604" = Hitachi SH7604
hardware manual (instruction timing appendix). "Mednafen" = the Mednafen
Saturn emulator as published in the libretro port
(github.com/libretro/beetle-saturn-libretro, mednafen/ss/, GPL): we read
its numbers, we copy none of its code. Mednafen says of itself "overall
timing is extremely approximate", so where SH7604 or a Sega manual gives a
number, that wins. Units: SH-2 cycles unless said otherwise.

## SH-2 instructions (SH7604)

Issue cycles: ALU, moves, shifts, DT, DIV1, CLRMAC 1. BRA, BSR, BRAF,
BSRF, JMP, JSR, RTS 2. BT/BF taken 3, not taken 1. BT/S, BF/S taken 2,
not taken 1. RTE 4. TRAPA 8. LDC Rm,SR/GBR/VBR 1, LDC.L @Rm+,x 3, STC 1,
STC.L 2, LDS/LDS.L/STS/STS.L 1. TAS.B 4. AND.B/OR.B/XOR.B/TST.B
#imm,@(R0,GBR) 3. SLEEP 3. MUL.L 2 (to 4), DMULS.L/DMULU.L 2 (to 4),
MULS.W/MULU.W 1 (to 3), MAC.L 3 (2 to 4), MAC.W 3 (2).

Pipeline: a register loaded from memory and used by the very next
instruction costs 1 more cycle. STS MACx right after a multiply waits for
the multiplier (MUL.L result ready 4 cycles after issue, MULS.W 3).
Interrupt entry: SH7604 gives 13 cycles from the interrupt being accepted
to the handler's first instruction (with no waits). Mednafen: 8 CPU
cycles + 2 stack writes + 1 vector read, taken one instruction late.

Division unit: 32/32 39 cycles, 64/32 39 cycles; overflow / divide by
zero ends after 6 cycles. Reading a result early waits until it is done.
(SH7604 ch. 10; Mednafen the same numbers.)

## Memory speed, SH-2 side (Mednafen ss.c, sh7095.inc, scu.inc)

Extra cycles for one access that misses the cache (cache-through):

| Area | Read B/W/L | Write B/W/L |
|------|-----------|-------------|
| BIOS ROM 0x00000000 | 8/8/16 | 8/8/16 |
| SMPC 0x00100000 | 0 | 0 |
| Backup RAM 0x00180000 | 8/8/16 | 8/8/16 |
| Low work RAM 0x00200000 | 7/7/14 | 7/7/14 |
| CD block 0x05800000 | 16/16/16 | 8/8/16 |
| Sound RAM/regs 0x05A00000 | 48 any size | 2, then the bus is busy 17 (+13 for a long's 2nd half) |
| VDP1 0x05C00000-0x05D7FFFF | 28 any size | 2, then busy 9 (+0/1) |
| VDP2 0x05E00000-0x05FBFFFF | 40 any size | 2, then busy 3 (+1) |
| SCU registers 0x05FE0000 | 8 | 4 |
| High work RAM 0x06000000 | 7 any size | 2, and the next access waits 2 more |

Low work RAM and BIOS are on the 16-bit bus: a long is two accesses. A-bus
CS0/CS1 depend on the ASR0 register. Writes to the B-bus (VDP1, VDP2,
sound) are buffered: the CPU pays 2 and the next B-bus access waits until
the buffer is empty. A read (or anything on the bus) after a write in the
same cycle costs 1 more (turnaround). The slave CPU pays 2-3 more per
access than the master.

Cache: hit costs nothing extra. A miss fills the 16-byte line: one normal
access then three burst reads (high work RAM: 7 for the line). Writes go
through (no allocate). 0x20000000 addresses never use the cache. 64 sets,
4 ways, 16-byte lines; two-way mode gives 2 KB of cache and 2 KB of RAM.

## VDP1 (Mednafen vdp1*.c)

Command fetch 16. Per screen line of a sprite or polygon: 8, plus 4 with
pre-clipping on (PCD off); lines outside the window: plans/22. Per dot drawn (including transparent and mesh
dots): 1; with MSB-on or half-transparency (read-modify-write) 6. Gouraud
4 per command, colour lookup table load 16, line 1 (+2 gouraud). Dot costs
times 1.1875 in 16-bit mode (1.09375 in 8-bit). Erase: about 1 per dot,
during V-blank. Frame buffers swap at the last line of V-blank (line 262
NTSC / 312 PAL), at its H-blank. Texel reads: no cost (not modelled).

## VDP2 (VDP2 manual, Mednafen vdp2.c)

Dots per line 427 (320/640 modes), 455 (352/704); one dot = 4 cycles. H
blank starts at dot 320/352. NTSC 263 lines, PAL 313. V-blank starts at
line 224/240/256, ends at line 262 (NTSC) / 312 (PAL). HCNT reads dot x 2.
VCNT jumps during V-sync (NTSC 224: line 237 reads 486). Register writes
take effect when written (the next line drawn); a mode change too.

V-blank details (Mednafen vdp2.c, read 2026-12-07): the SCU's V-blank OUT
signal drops on the last line (262 NTSC / 312 PAL, at the H-sync of the
line before); the TVSTAT V-blank bit clears with the new frame (line 0).
VCNT from vertical sync on reads line + (0x200 - lines in the frame), so
the last line reads 0x1FF; sync starts at line 237 (NTSC 224 lines), 245
(NTSC 240), 259 / 267 / 275 (PAL 224 / 240 / 256), one line earlier when
interlaced. Mednafen's line counter moves at the H-sync point (dot 347 /
375); ours at dot 0 (a difference of about 80 dots, not modelled).

## SMPC (Mednafen smpc.c; SMPC clock 4 MHz)

Every command 92 SMPC clocks. INTBACK status 1044 total (then the SCU
interrupt), SETTIME 472, SETSMEM 326. Pad data (INTBACK peripheral part)
waits for V-blank OUT, then about 380 + 804 per port. CKCHG waits about 4
V-blank edges. SYSRES happens at the next frame start.

## SCU (Mednafen scu.inc, SCU manual)

Timer 0: +1 at each H-blank IN, reset at V-blank OUT. Timer 1: counts
dots, reloads at H-blank IN. DSP: 2 cycles per instruction. DMA to the
B-bus: VDP1/VDP2 1 per 16-bit word, sound 13; DMA to/from A/B bus does not
stop the CPUs except through bus sharing.

## Not found in any source

Per-texel VDP1 cost, mid-line VDP2 register changes (which dot), the cost
of the CPUs sharing the bus exactly, A-bus write buffering. These stay
"unknown" until measured on a real Saturn.
