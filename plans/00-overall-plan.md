# Saturn static recompiler: overall plan

Status: approved; step 1 started 2026-11-24.
Target: macOS (Apple Silicon and Intel), clang, CMake, SDL3. Everything, including the recompiler, is written in C.

## Goal

Translate Sega Saturn SH-2 machine code into C ahead of time, and link it
with a C runtime that provides the rest of the machine (second CPU, memory
map, VDP1/VDP2, SCU, SMPC, sound, CD). The result is a native macOS program.

## Ground rules (carried over from the NES project)

1. **Keep the recompiler generic.** The recompiler knows the SH-2 and
   nothing about any particular program. No per-program patches, hashes or
   hand-written hacks in the recompiler. Saturn hardware lives in the
   runtime, not in the recompiler.
2. **Test material.** (Changed 2026-12-19: Serge's own commercial discs may
   be run and debugged too; nothing from them goes into the repository.)
   Test with the project's own generated SH-2
   test programs and with free/homebrew software we build or download from
   its authors. Never Sega's BIOS: the runtime boots
   programs with its own high-level BIOS replacement (HLE, step 5).
3. **One plan file per stage.** Before a step starts, it gets its own plan
   file in `plans/` (for example `plans/01-sh2-core.md`). Work starts only
   when Serge says "Yes, do step N".
4. **Commits only on request.** Commit only when Serge says "Commit ...".
   Never push, merge or open a PR without asking.
5. **Honest checks.** Every check is proven to catch problems by breaking
   the code on purpose in a scratch copy (never with `git checkout`), seeing
   the check fail, then confirming the real tree passes. Only real `FAIL`
   lines count as failures.

## Why the Saturn is harder than the NES

- **Two CPUs.** Master and slave SH-2 share memory and talk through
  shared RAM and the FRT input-capture line. They must be interleaved in
  small time slices with sync points.
- **Code is loaded from disc into RAM**, not run from a fixed ROM. The
  recompiler works on the program image as it is loaded (IP.BIN plus the
  first-read file), and the runtime must cope with code it has not seen
  (overlays, code copied later, self-modifying code).
- **Delay slots and literal pools.** Every SH-2 branch has a delay slot,
  and constants live in PC-relative pools mixed in with the code, so code
  discovery must tell code from data.
- **Many chips.** VDP1, VDP2, SCU (with its own DSP), SMPC, SCSP (with a
  68000 sound CPU and its own DSP) and the CD block.

The answer to "code we did not see" is the same throughout: a reference
SH-2 **interpreter** that the recompiled code falls back to. The
interpreter is built first, is the oracle for every recompiler test, and
logs every address it had to run so a second recompile pass can pick it up.

## Proposed layout

```
plans/           one plan file per stage
recomp/          the generic SH-2 -> C recompiler
tools/sh2asm/    small SH-2 assembler for our own test programs
runtime/         C runtime: CPUs, memory, chips, SDL front end
runtime/hle/     free BIOS replacement
tests/           generated test programs, expected results, runner
app/             macOS .app packaging
```

## Steps

Each step ends with tests that pass, and the checks themselves proven by a
deliberate break. Each step gets its own detailed plan file before it
starts.

### Step 1. Project skeleton and SH-2 reference interpreter
- CMake project, `make test` style runner that prints `PASS`/`FAIL` lines.
- SH-2 (SH7604) instruction decoder covering the whole ISA, including
  delay slots, illegal slot instructions, MAC/DMUL, T-bit ops, SR/GBR/VBR,
  exceptions (TRAPA, address error, illegal instruction).
- A small SH-2 assembler (`tools/sh2asm`) so tests are written as
  readable assembly and assembled by us, with no outside toolchain.
- Per-instruction tests: each runs a tiny program in the interpreter and
  checks registers, flags and memory against expected values.
- Exit: every instruction has at least one test; deliberate breaks of a
  few opcodes are caught.

### Step 2. SH-2 static recompiler (single CPU)
- Code discovery from entry points: follow branches and calls, handle delay
  slots, recognise literal pools as data, find jump tables where possible.
- Emit C: one function per discovered block or routine, with explicit
  register state, so the output is readable and debuggable.
- Indirect jumps (JMP/JSR/RTS/RTE to computed addresses) go through a
  dispatcher table; anything not in the table falls back to the
  interpreter and is logged.
- Differential testing: run every test program both interpreted and
  recompiled and compare full CPU and memory state.
- Exit: all step 1 programs give identical results recompiled; a set of
  larger generated programs (loops, calls, jump tables) passes too.

### Step 3. Two CPUs and the SH-2 on-chip peripherals
- Master and slave CPUs with their own state, run in interleaved time
  slices with cycle counting; sync points on shared-memory and FRT access.
- On-chip modules: interrupt controller, FRT (incl. input capture used for
  master/slave signalling), DIVU, DMAC, WDT, bus state controller, cache
  (cache-through and purge address areas, cache as RAM).
- Recompiled code yields to the scheduler at sensible points (backward
  branches, waits on memory).
- Exit: two-CPU test programs (handshakes, mailbox, divider, DMA)
  produce the same results interpreted and recompiled.

### Step 4. Saturn memory map and SMPC
- Full address map: low/high work RAM, BIOS area (empty, served by HLE),
  backup RAM, A-bus/cart area, CD block, SCSP, VDP1, VDP2, SCU registers,
  with mirrors and correct 8/16/32-bit access rules. Fast paths for work
  RAM, dispatch for I/O.
- SMPC: commands (slave on/off, reset, INTBACK for pads and RTC), pad
  input from keyboard and game controllers via SDL.
- Minimal SCU interrupt routing (V-blank, H-blank, SMPC) so later steps
  can raise interrupts; the full SCU comes in step 8.
- Exit: memory-map tests (reads, writes, mirrors, access widths) and SMPC
  command tests pass.

### Step 5. Loading programs and the free BIOS replacement
- Read disc images (ISO and BIN/CUE), parse IP.BIN, load the first-read
  file to its load address.
- HLE BIOS in C: set up what the real BIOS leaves behind (vectors, stack,
  the standard BIOS service calls programs use, slave CPU start), then jump
  to the program. No Sega code involved.
- Recompiler input becomes "loaded image + load address + entry points",
  so it stays generic.
- Runtime checks that recompiled blocks still match RAM (hash per block);
  changed or unknown code runs in the interpreter and is logged for a
  second recompile pass.
- Exit: our own test disc images boot and run to completion.

### Step 6. VDP2 (backgrounds and display)
- Comes before VDP1 because VDP2 is what puts pixels on screen; VDP1
  draws into a framebuffer that VDP2 shows as the sprite layer.
- SDL window and presentation, display timing driving V-blank/H-blank.
- NBG0-3 in cell and bitmap modes, colour RAM modes, scrolling, priority,
  colour calculation, windows, line/vertical scroll. RBG0/RBG1 rotation as
  a later sub-step.
- Exit: generated test screens match reference images pixel for pixel
  (reference images checked in, produced from our own test programs).

### Step 7. VDP1 (sprites and polygons)
- Command tables, normal/scaled/distorted sprites, polygons, polylines,
  lines, colour modes, Gouraud shading, clipping, framebuffer swap and
  erase, and handing the framebuffer to VDP2 as the sprite layer.
- Exit: test scenes match reference images.

### Step 8. SCU
- Full interrupt controller (mask, priority, acknowledge), DMA levels 0-2
  incl. indirect mode, timers 0/1, A-bus interface.
- SCU DSP (interpreted, it is small).
- Exit: DMA, timer and DSP test programs pass; earlier steps' tests still
  pass with the real SCU in place of the stub.

### Step 9. Sound (SCSP and 68000)
- 512 KB sound RAM, 32 SCSP slots (PCM and FM), envelopes, mixing, SCSP
  timers and interrupts, SCSP DSP, SDL audio output.
- The 68000 sound CPU runs in an interpreter first (its driver is
  uploaded at run time). A 68000 front end for the recompiler can come
  later if it is worth it.
- Exit: generated sound tests produce the expected sample output
  (compared numerically, not by ear).

### Step 10. CD block (high-level)
- HLE of the CD block's command interface: status, reading sectors,
  buffers and filters, the ISO 9660 file system, CD audio tracks.
- Reads from the same disc images as step 5.
- Exit: test discs that read files and play audio tracks work.

### Step 11. macOS app
- `.app` bundle, open-disc dialog, controller support, backup RAM saved to
  disk, basic settings (scale, full screen, audio).
- Exit: a recompiled homebrew program runs as a double-clickable app.

### Step 12. Wider homebrew testing and hardening
- Build free homebrew (for example the examples of an open-source Saturn
  SDK) and run it; fix what breaks in the generic recompiler or runtime.
- Once sound, the CD block and the rest of the hardware are done, also
  run Saturn homebrew demos and games that their authors released for
  free (downloaded from the authors, licence checked). Still never
  commercial discs and never Sega's BIOS.
- Each one that shows a difference from the real hardware becomes a small
  test program of our own that reproduces it, so the fix is checked by
  `check.sh` from then on. The aim is the most accurate Saturn recompiler
  we can make: accuracy first, then speed.
- Performance work: fewer scheduler switches, faster memory paths.

## Testing approach (all steps)

- The interpreter is the oracle: every recompiled result is compared with
  the interpreted result for the same program.
- Test programs are our own, written in assembly for `tools/sh2asm` (and
  later in C with a free SDK). Expected results are checked in.
- The runner prints one `PASS` or `FAIL` line per test and a total. Only
  `FAIL` lines count.
- Every new check is proven by a deliberate break in a scratch copy of the
  tree.

## Decisions

- 2026-11-24: the recompiler is written in C, and the runtime uses SDL3.
- 2026-12-04: Serge set the goal as the best and most accurate Saturn
  recompiler. Step 12 adds testing with freely released homebrew demos and
  games once the hardware is complete (never commercial discs).
- 2026-12-19: Serge allowed testing with his own commercial discs, for
  study. Nothing from them goes into the repository.
