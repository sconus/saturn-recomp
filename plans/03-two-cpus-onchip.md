# Step 3: two SH-2 CPUs and the SH-2 on-chip peripherals

Status: done, not committed (Serge gave the go-ahead for step 3 on 2026-12-02).

## Goal

Run a master and a slave SH-2 side by side, each with its own on-chip
peripherals and cache, and get exactly the same result whether each CPU
runs in the interpreter or in recompiled code.

## The central problem: two CPUs, two ways of running, one answer

The interpreter stops after any instruction; recompiled code only checks
in at a few places. If the two CPUs were switched at "whatever instruction
the slice ran out on", the interpreter and the recompiled code would switch
at different moments and two-CPU programs would give different results.

So the runtime defines **event points**, the only places where a CPU may
stop, take an interrupt or let the other CPU run. They depend only on the
program, never on how it is executed:

1. before an instruction that reads or writes memory through the bus
   (loads, stores, TAS, MAC, AND.B and friends, LDC.L/STS.L, TRAPA; for a
   delayed branch, when its slot does, or the branch is RTE). PC-relative
   literal loads are not event points: code and its literals are treated
   as fixed.
2. right after any taken jump: branches, calls, returns, TRAPA, exceptions
   and interrupt entry.

At an event point a CPU stops if its cycle count has reached `yield_at`,
and otherwise takes a pending interrupt whose level is above the SR mask.
The interpreter and the recompiled code check the same condition at the
same points, so both stop in exactly the same places. A stop before a
memory instruction in the middle of a block needs a resume point: the
recompiler gives each such instruction a label and a dispatcher entry.

`yield_at` is the smallest of: the other CPU's cycle count plus a quantum
Q, the next time an on-chip peripheral needs attention, and the run's
cycle limit. The scheduler always runs the CPU that is further behind
(the master on a tie). Smaller Q means a tighter interleave; every two-CPU
test runs at several values of Q (1, 16 and 200 cycles), and must give
the same result interpreted and recompiled at each one.

## What gets built

1. **CPU core changes** (`runtime/sh2/sh2.[ch]`): interrupt acceptance
   (push SR and PC, raise the mask, jump through VBR), wake from SLEEP,
   event points as above, instruction fetch through a side-effect-free
   bus read (so the cache only sees data accesses, the same in the
   interpreter and recompiled code). Single-CPU behaviour does not change.
2. **On-chip modules** (`runtime/sh2/sh2_onchip.[ch]`), one set per CPU,
   at 0xFFFFFE00-0xFFFFFFFF:
   - INTC: IPRA, IPRB, VCRA-VCRD, VCRWDT, ICR; fixed priority order for
     sources on the same level; external IRL input kept as an API for the
     SCU in step 4/8.
   - FRT: counter with /8 /32 /128 clocks, compare A (with clear) and B,
     overflow, input capture (the line the other CPU pulses), the TEMP
     register for 16-bit values through byte accesses, three interrupts.
   - DIVU: 32/32 and 64/32 signed division, overflow flag and interrupt,
     register mirrors.
   - DMAC: two channels, auto-request, byte/word/long/16-byte units,
     increment/decrement/fixed addressing, TE flag and end interrupt,
     DMAOR. The copy happens when the transfer ends, at a computed time.
   - WDT: interval timer mode with interrupt, watchdog mode sets WOVF,
     keyed 16-bit writes (0xA5/0x5A).
   - BSC: keyed 32-bit writes (0xA55A), BCR1 tells master from slave.
   - Cache: 4 KB, 4-way, 64 sets of 16-byte lines, LRU, write-through,
     CCR (enable, two-way mode, purge, replacement disable, way select),
     cache-through area (0x2...), associative purge (0x4...), address
     array (0x6...), data array / cache as RAM (0xC...). With the cache
     on, a CPU can read stale data after the other CPU or a DMA writes
     RAM, as on real hardware.
   Registers without behaviour (SCI, UBC, standby) are plain storage.
3. **Two-CPU test machine** (`runtime/sh2/dualsh2.[ch]`): two chips, 1 MB
   of shared RAM, the two input-capture lines (a write to 0x01000000-
   0x017FFFFF pulses the slave's FRT input, 0x01800000-0x01FFFFFF the
   master's; these are the Saturn's MINIT/SINIT at 0x21000000/0x21800000
   through the cache-through area) and the scheduler. Step 4 replaces the
   RAM with the full Saturn memory map.
4. **Recompiler changes** (still generic SH-2 only): event checks before
   memory instructions and on taken branches, resume labels, jumps that
   mark the next instruction as an event point.
5. **Two-CPU harness** (`tests/harness/dualtest.c`): runs one program on
   the two-CPU machine interpreted and recompiled at each Q, checks its
   EXPECT lines, and compares both CPUs, all RAM, the peripheral state and
   the cache contents.

## Test program format additions

```
; SLAVE   label             the slave starts here (no SLAVE line: slave off)
; EXPECT  s.r0=5 ...        "s." prefix: slave registers; plain: master
```

## Test programs

- `tests/onchip/`: one CPU and its peripherals: DIVU (32/32, 64/32,
  negative, overflow, interrupt), FRT (counting, compare match with
  clear, overflow interrupt, TEMP register), WDT (interval interrupt,
  keyed writes), DMAC (long/word/byte/16-byte, decrement, fixed source,
  end interrupt, TE polling), BSC (keys, master bit), interrupt priority
  and nesting, wake from SLEEP, cache (stale read after a write that goes
  around the cache, purge, cache as RAM, address array).
- `tests/dual/`: mailbox, spinlock with TAS, ping-pong handshake through
  the input-capture interrupt, slave sleeping until signalled, both CPUs
  using DIVU and DMA at the same time, parallel sum split between the CPUs.
- The step 1 and 2 programs also run on the new machine (slave off) and
  must give their old results.

## Simplifications (each noted so later steps can revisit)

- DMA: no cycle stealing; the whole copy appears at the end time.
- DIVU: results are available at once (no 39-cycle wait); overflow
  results are our own choice (saturated quotient), not measured hardware.
- No watchdog reset, no NMI, no SCI behaviour, no refresh timer.
- Interrupt entry costs 13 cycles; no interrupt-blocking after LDC/STC.
- Cache LRU follows the SH7604 manual's six-bit scheme as far as we know
  it; the instruction side of the cache is not modelled.
- Fidelity of timing between the CPUs is only as good as Q; the aim of
  this step is that both ways of running agree exactly.

## How the checks are proven

New entries in `scripts/breaks.sh`, each in a scratch copy: wrong FRT
compare/clear, DIVU remainder sign, DMA decrement, WDT key, cache purge
not purging, LRU wrong, interrupt priority order, interrupt mask
compare, input capture to the wrong CPU, a missing event check in the
recompiler, a missing resume label, the scheduler running the wrong CPU,
the harness not comparing the slave, peripherals or cache.

## Exit criteria

- All step 1-2 checks still pass; step 3 programs pass their EXPECT lines
  and give identical state interpreted and recompiled at every Q.
- Every deliberate break is caught; the real tree passes.
- Clean build with `-Wall -Wextra`.
- Nothing committed until Serge says "Commit ...".

## Result (2026-12-02)

`scripts/check.sh`: 261 PASS, 0 FAIL, no compiler warnings (generated C
included), about 25 seconds on the Mac. `scripts/breaks.sh`: 68 of 68
deliberate breaks caught (36 from steps 1-2, 32 new).

- All 57 step 1-2 programs still give identical state interpreted and
  recompiled, and now also when the recompiled run is stopped and resumed
  every 3 cycles (this exercises every resume point). They also run on
  the new chip with the slave off and give their old results.
- 9 peripheral programs (`tests/onchip/`): DIVU, DIVU interrupt, FRT
  compare-match interrupts waking SLEEP, WDT, DMAC (three transfer kinds,
  end interrupt), BSC keys, cache (stale copy, purge, address array,
  cache as RAM), interrupt priority, and interrupts landing on calls and
  returns.
- 5 two-CPU programs (`tests/twocpu/`), each at Q = 1, 16 and 200: mailbox,
  TAS spinlock, input-capture ping-pong, parallel sum with DMA and both
  DIVUs, cache coherency between the CPUs. All pass their EXPECT lines at
  every Q and are identical interpreted and recompiled.
- 8 exact-value unit tests (`tests/harness/onchip_unit.c`), including the
  FRT and its next-event time against a count-by-count model over 400
  random settings each, and the cache against true least-recently-used
  over 2000 random accesses.

### What the breaks found

The first pass missed 3 of 31 new breaks; each led to a better test:
- a wrong LRU update for one way: the old hand-made access order did not
  touch that bit, so the unit test now checks LRU on random sequences;
- recompiled code checking `level > mask + 1`: every test used levels well
  above the mask, so the DIVU interrupt test now uses level 1 over mask 0;
- recompiled calls and returns not marking the next instruction as an
  event point: no test had an interrupt arriving during calls, so
  `irq_timing.s` adds one (a WDT firing every 32 cycles).
A check-script gap also showed up early: a test runner that crashed was
not counted. A crash (killed by a signal) is now a FAIL line of its own.

### Decisions made along the way

- Event points are defined by the program only (see above), and the SH2
  struct keeps an `ev` flag so a stop or a jump makes the next boundary an
  event point in both ways of running.
- The CPU fetches instructions through a separate side-effect-free bus
  call, so the cache only sees data accesses.
- Instruction fetch from a cached line returns the cached copy; reads of
  the purge area return 0; areas 4-5 go to the external bus.
- Writes to the address array take tag, valid and LRU from the data.
- Two-CPU test programs wait by spinning on a counter rather than SLEEP
  when a wake-up could arrive before the SLEEP (a lost wake-up is a real
  hardware race, not a runtime bug).

### Follow-ups

- Step 4 replaces the 1 MB test RAM with the Saturn memory map and gives
  the external IRL input (`sh2chip_set_irl`) to the SCU.
- Not modelled yet: NMI, watchdog reset, SCI, refresh timer, DMA cycle
  stealing, DIVU wait cycles, the instruction side of the cache.
- The LRU bit layout and the overflow results of the DIVU follow our
  reading of the SH7604 manual; check them against real hardware notes
  when a free reference turns up.
