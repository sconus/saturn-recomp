# Step 4: Saturn memory map, SMPC and minimal SCU interrupts

Status: done, not committed (Serge gave the go-ahead for step 4 on 2026-12-02).

## Goal

Put the two SH-2 chips from step 3 on the real Saturn address map, add
the SMPC (the system manager: slave CPU on/off, INTBACK with status, clock
and pads), and a small SCU interrupt router so later steps (VDP2 timing,
CD, sound) can raise interrupts on the master CPU. As before, every test
program must give exactly the same result interpreted and recompiled.

## What gets built

1. **Memory map** (`runtime/saturn/saturn.[ch]`). The external bus for
   both chips. The SH7604 drives 27 address lines, so the address is taken
   modulo 0x08000000. A table of 64 KB pages points each page at a region
   with its own mirror mask, so work RAM and the other plain memories are
   read and written directly (the fast path); everything else goes to a
   device function.

   | Address               | What                    | Size, mirrors                 | Access |
   |-----------------------|-------------------------|-------------------------------|--------|
   | 0x00000000-0x000FFFFF | BIOS area (ROM)         | 512 KB, twice                 | read; writes ignored. Filled by the host (the free HLE BIOS in step 5); empty now |
   | 0x00100000-0x0017FFFF | SMPC registers          | 128 bytes, repeated           | bytes at odd addresses |
   | 0x00180000-0x001FFFFF | backup RAM              | 32 KB at odd addresses, 64 KB window repeated | bytes at odd addresses |
   | 0x00200000-0x003FFFFF | low work RAM            | 1 MB, twice                   | 8/16/32 |
   | 0x01000000-0x017FFFFF | MINIT                   | -                             | write: slave FRT input capture |
   | 0x01800000-0x01FFFFFF | SINIT                   | -                             | write: master FRT input capture |
   | 0x02000000-0x04FFFFFF | A-bus CS0/CS1 (cartridge) | no cartridge                | reads 0xFF bytes, writes ignored; RAM cartridge: plans/23 |
   | 0x05800000-0x058FFFFF | CD block registers      | 64 bytes, repeated            | 16/32 (plain storage until step 10) |
   | 0x05A00000-0x05AFFFFF | sound RAM               | 512 KB, twice                 | 8/16/32 |
   | 0x05B00000-0x05BFFFFF | SCSP registers          | 4 KB, repeated                | 8/16/32 (plain storage until step 9) |
   | 0x05C00000-0x05C7FFFF | VDP1 VRAM               | 512 KB                        | 8/16/32 |
   | 0x05C80000-0x05CFFFFF | VDP1 framebuffer        | 256 KB, twice                 | 8/16/32 |
   | 0x05D00000-0x05D7FFFF | VDP1 registers          | 32 bytes, repeated            | 16/32 (plain storage until step 7) |
   | 0x05E00000-0x05EFFFFF | VDP2 VRAM               | 512 KB, twice                 | 8/16/32 |
   | 0x05F00000-0x05F7FFFF | VDP2 colour RAM         | 4 KB, repeated                | 16/32 |
   | 0x05F80000-0x05FBFFFF | VDP2 registers          | 512 bytes, repeated           | 16/32 (plain storage until step 6) |
   | 0x05FE0000-0x05FEFFFF | SCU registers           | 256 bytes, repeated           | 32 (byte and word writes merge) |
   | 0x06000000-0x07FFFFFF | high work RAM           | 1 MB, 32 times                | 8/16/32 |
   | everything else       | nothing                 | -                             | reads 0, writes ignored, counted |

   Access rules for the devices that are 16 bits wide: a 32-bit access is
   two 16-bit accesses, high half first; a byte read returns the matching
   half; a byte write is ignored and counted (VDP1/VDP2 registers, CD
   registers; colour RAM takes it since step 20). For the 8-bit devices (SMPC, backup RAM) a wider
   access is made of byte accesses; even bytes read 0xFF and ignore
   writes.

2. **SMPC** (`runtime/saturn/smpc.[ch]`): registers IREG0-6, COMREG,
   OREG0-31, SR, SF, PDR1/2, DDR1/2, IOSEL, EXLE. Writing COMREG starts a
   command; it finishes a fixed time later (our estimates, in CPU cycles),
   then OREG31 holds the command number and SF goes back to 0.
   - MSHON, SSHON (reset the slave and start it from the reset vector in
     the BIOS area: PC from 0x00000000, R15 from 0x00000004), SSHOFF.
   - SNDON/SNDOFF, CDON/CDOFF, SYSRES, CKCHG352/CKCHG320, NMIREQ,
     RESENAB/RESDISA: their flags are kept and reported by INTBACK; the
     hardware they act on comes in later steps.
   - INTBACK: status (reset/clock flags, real-time clock, cartridge and
     area code, system status, SMPC memory) and/or pad data for two ports
     (standard digital pad, or nothing connected), in 15-byte or 0-byte
     port mode, with the continue/break handshake through IREG0. Each
     batch of results raises the SCU's system manager interrupt.
   - SETTIME and SETSMEM. The clock advances with CPU time from a start
     date the host chooses (2000-01-01 by default), so tests are repeatable.
   - Pad input is a host call (`smpc_set_pad`). Keyboard and game
     controllers through SDL are connected in step 6 when SDL arrives.
3. **Minimal SCU interrupts** (`runtime/saturn/scu.[ch]`): IMS (mask),
   IST (status, writing 0 clears a bit), the 14 internal sources and the
   16 A-bus sources with their fixed levels and vectors 0x40-0x4D,
   0x50-0x5F. The highest unmasked pending source drives the master's
   IRL lines and vector. When the master takes the interrupt, that source
   stops driving the line until it is raised again (its IST bit stays set
   until the program clears it). Other SCU registers are plain storage
   until step 8; the version register reads 4.
4. **Blanking stand-in**: until VDP2 timing arrives in step 6, the
   machine can raise H-blank IN, V-blank IN and V-blank OUT on a simple
   fixed schedule set by the host (off by default). Only tests use it.
5. **Machine and scheduler** (`saturn.c`, small additions to
   `dualsh2.[ch]`): the step 3 scheduler gets an external bus and
   machine hooks: machine time is the master's cycle count, machine
   events (SMPC commands finishing, blanking) are processed between CPU
   runs, and the master stops at the next machine event, so both ways of
   running see events at the same places. The slave starts switched off,
   as on a real Saturn. The 1 MB test machine from step 3 stays for the
   step 1-3 programs.
6. **Assembler**: a `.base ADDR` directive so test programs can be built
   to run in high work RAM (0x06004000), and the recompiler gets that base.
7. **Tests**:
   - `tests/harness/saturn_unit.c`: exact checks from C of every region
     (read back, mirrors, all three widths, rules for odd/even bytes and
     ignored writes), SMPC commands and their results, INTBACK layouts,
     the clock across month/year ends and leap years, SCU priority, mask,
     status clearing and acknowledge.
   - `tests/saturn/*.s`: programs run on the Saturn machine, interpreted
     and recompiled at Q = 1, 16, 200, checked against EXPECT lines and
     compared in full (both CPUs, peripherals, caches, all Saturn memory
     and device state): memory map from the CPU side, SMPC INTBACK with
     interrupt handler and pads, SSHON/SSHOFF starting and stopping the
     slave, SCU interrupt priority and masking with the blanking stand-in,
     MINIT/SINIT between the CPUs on the Saturn map.

## Test program format additions

```
        .base   0x06004000        ; the image starts here (first line of code)
; SATURN                          run on the Saturn machine (tests/saturn/)
; SATURN pad1=0x1234 pad2=none blank=PERIOD,LINES,VBLANK_LINE
; SLAVE  label                    on the Saturn: the reset vector SSHON uses
```

## Simplifications (each noted so later steps can revisit)

- Command times, the INTBACK status/peripheral layouts and the SR bits
  follow our reading of public SMPC documentation; check them against a
  free reference when one turns up. No SH-2-direct pad mode (PDR/DDR are
  plain storage), no multitap, no SYSRES/NMI action, no clock change
  effect on timing.
- The SCU only routes interrupts; DMA, timers and the DSP come in step 8.
  The slave CPU's own blanking interrupts are not wired yet.
- Unmapped reads return 0; real hardware returns whatever was last on
  the bus.
- Wait states differ by region on real hardware; every access still costs
  the same as in step 3.

## How the checks are proven

New entries in `scripts/breaks.sh`, each in a scratch copy: a wrong work
RAM mirror mask, high work RAM fast path writing the wrong byte order,
backup RAM even bytes stored, VDP2 register byte writes accepted, a
16-bit device split in the wrong order, the SMPC finishing commands at
once, SSHON not resetting the slave, INTBACK pad bytes wrong, the clock
not carrying into the next month, SCU priority reversed, IMS ignored,
IST write setting instead of clearing, acknowledge not stopping the line,
machine events not bounding the master, the harness not comparing Saturn
memory, `.base` ignored by the recompiler.

## Exit criteria

- All step 1-3 checks still pass; step 4 unit tests and programs pass,
  identical interpreted and recompiled at every Q.
- Every deliberate break is caught; the real tree passes.
- Clean build with `-Wall -Wextra`.
- Nothing committed until Serge says "Commit step 4".

## Result (2026-12-02)

`scripts/check.sh`: 281 PASS, 0 FAIL, no compiler warnings (generated C
included). `scripts/breaks.sh`: 102 of 102 deliberate breaks caught (68
from steps 1-3, 34 new).

- All step 1-3 checks still pass on the unchanged 1 MB test machine.
- 7 unit test groups (`tests/harness/saturn_unit.c`): every region case by
  case (32 cases: mirrors, widths, ignored writes, counters), 200000
  random accesses to the plain memories against an independent model,
  SMPC commands and timing, INTBACK bytes, the clock across month, year
  and century ends, SCU routing, machine events.
- 5 programs (`tests/saturn/`), each at Q = 1, 16 and 200, identical
  interpreted and recompiled: memory map from the CPU, INTBACK through
  the SMPC interrupt with continue and a pressed pad, SMPC commands
  polled through SF, SSHON/SSHON/SSHOFF driving the slave, and SCU
  interrupts from the blanking stand-in (priority order checked from a
  log; the H-blank handler never clears IST, so only the acknowledge
  keeps it from firing again).
- 2 new assembler error tests for `.base`.

### What the breaks found

All 34 new breaks were caught on the first run. Writing them turned up
one gap before it ran: no program depended on the acknowledge (every
handler cleared its own IST bit), so `scu_blank.s` now has a handler that
leaves its bit set.

### Decisions made along the way

- The SCU keeps an "accepted" bit per source next to IST, so IST stays
  readable after the CPU takes an interrupt but the line is not driven
  again until the source is raised again.
- SF goes back to 0 after each INTBACK batch, also while the SMPC waits
  for continue/break.
- SMPC command effects (slave on/off, interrupts) happen only between CPU
  runs, at machine time = the master's cycle count; a write schedules the
  end time from the writing CPU's own cycle count.
- Instruction fetch on the Saturn bus is side-effect free (no counters).

### Follow-ups

- Step 5 fills the BIOS area (vector table) with the free HLE BIOS.
- Step 6 replaces the blanking stand-in with VDP2 timing and connects
  SDL keyboard/controllers to `smpc_set_pad`.
- Not modelled yet: SH-2-direct pad mode, multitap, SYSRES/NMI actions,
  clock-change timing, the slave's own blanking interrupts, wait states.
- Long runs: start `scripts/breaks.sh` detached (`nohup`), because a
  restart of the Claude session stops jobs it started.
