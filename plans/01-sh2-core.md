# Step 1: project skeleton and SH-2 reference interpreter

Status: done, not committed (Serge said "Yes, do step 1" on 2026-11-24).
The first build was lost with the cloud session; rebuilt on the Mac on
2026-11-30 from this plan. The results below are from the rebuild.

## Goal

A tested SH-2 (SH7604) interpreter that later steps use as the oracle for
the recompiler and as the fallback for code the recompiler did not see.
Plus the tools to write test programs without any outside toolchain.

## What gets built

1. **CMake skeleton** (C11, clang on macOS, also builds with gcc on Linux).
   No SDL yet: nothing in this step draws or plays sound.
2. **One shared instruction table** (`runtime/sh2/sh2_isa.c`). Every SH-2
   instruction appears once, with its mnemonic, operand syntax, bit
   pattern and cycle count. The decoder, the disassembler and the
   assembler are all driven by this table, so they cannot disagree.
3. **Disassembler** (`runtime/sh2/sh2_disasm.c`), table-driven. Its output
   can be fed back into the assembler.
4. **Assembler** (`tools/sh2asm/`), a small two-pass assembler, GNU-style
   SH syntax (`mov r1,r2` copies r1 into r2). Labels, expressions,
   `.org .byte .word .long .align .space .equ`, PC-relative literals and
   branch targets by label. Usable as a library and as a CLI tool.
5. **Interpreter** (`runtime/sh2/sh2.c`): all SH-2 instructions, delay
   slots, the T/S/Q/M bits, MAC saturation, DIV0/DIV1, exceptions
   (general illegal, slot illegal, CPU address error on misaligned
   access, TRAPA), SLEEP. Memory goes through a small bus interface
   (read/write 8/16/32, big-endian) so the Saturn memory map can plug in
   at step 4. A memory access that faults aborts the instruction before
   any register changes.
6. **Tests**, all printing one `PASS` or `FAIL` line each and a total:
   - ISA table check: no two table entries match the same opcode, and
     every entry has the shape its operand syntax implies.
   - Known encodings: a hand-written list of instructions and their hex
     encodings from the SH-2 manual's formats, assembled and compared.
     This is the check that is independent of the table.
   - Round trip over all 65,536 opcodes: decode, disassemble, assemble,
     and require the same 16 bits back.
   - Instruction tests: small assembly programs in `tests/sh2/`, each
     with `; EXPECT` lines for registers, flags, MAC and memory. They run
     in the interpreter until SLEEP. Every instruction has at least one.
   - Assembler error tests: bad input must be rejected (out-of-range
     branch, misaligned literal, unknown mnemonic).

## Test program format

```
; TEST short description
; EXPECT r0=0x00000003 t=1
; EXPECT macl=0x00000010 mem32[0x00002000]=0x12345678
start:
        mov     #1,r0
        ...
        sleep
```

The runner loads the program at address 0, starts at label `start` (or
0), with 1 MB of RAM, R15 = 0x000F0000, SR = 0x000000F0, VBR = 0 and all
other registers 0. It stops at SLEEP; more than 1,000,000 instructions
is a FAIL (timeout).

## Points that need care, and the choices made

- **Delay slots.** The branch target is computed before the slot
  instruction runs (so `jmp @r1` with `mov #0,r1` in the slot still goes
  to the old r1). PR is written before the slot runs.
- **Slot illegal.** A branch, RTE, TRAPA, BRAF/BSRF or an undefined
  opcode in a delay slot raises the slot illegal exception (vector 6),
  with the branch's address saved as PC.
- **PC-relative loads in a delay slot** use the slot instruction's own
  address + 4. The manual's exact rule here is not confirmed yet; no
  test relies on it, and it is listed as a follow-up.
- **Address error saved PC.** For a misaligned data access the saved PC
  is the address of the instruction after the faulting one. This is the
  best reading of the manual so far and is marked for re-checking in
  step 3, when exceptions and interrupts get their full treatment.
- **Cycle counts** are the manual's issue cycles per instruction (taken
  branches cost more). Exact pipeline and wait-state timing waits for
  step 3.
- **Interrupts** are not in this step (no interrupt sources exist yet);
  step 3 adds them.

## How the checks are proven

After everything passes, a scratch copy of the tree gets deliberate
breaks, one at a time (for example: ADDC drops the carry, DIV1 flips Q
wrong, one table entry gets a wrong bit pattern, the assembler gets a
branch displacement off by one, the delay slot runs after the jump). Each
break must produce real `FAIL` lines. The real tree must then still pass.

## Exit criteria

- Clean build with warnings on (`-Wall -Wextra`) and no warnings.
- All tests pass; every SH-2 instruction is covered by at least one
  instruction test.
- Every deliberate break is caught.
- Nothing committed until Serge says "Commit ...".

## Result (rebuilt on the Mac, 2026-12-01)

- Apple clang 17, no compiler warnings. CMake is not installed on the Mac,
  so `scripts/check.sh` builds with `cc` directly; no CMakeLists.txt yet.
- The table has 142 instruction forms covering 53,752 valid opcodes (the
  same count as the first build); the round trip over all 65,536 opcodes
  has no mismatches.
- 145 hand-checked encodings, now covering every one of the 142 forms (the
  first deliberate-break run showed a wrong pattern for an instruction with
  no hand-checked encoding went unnoticed, so the check now requires one
  per form).
- 36 instruction test programs plus 12 assembler error tests. Coverage
  confirms every form and the illegal-opcode path run in a passing test.
- Deliberate breaks for this step: 16, all caught (see the table in
  plans/02-sh2-recompiler.md, which lists the breaks of both steps).

## Follow-ups carried to step 3

- Confirm against the manual: the saved PC for a data address error, the
  PC used by a PC-relative load in a delay slot, and what
  `mov.l Rm,@-Rn` stores when n == m (we store Rm's old value).
- Interrupts, and the rule that interrupts are not taken right after
  certain instructions.
- Real timing (pipeline stalls, wait states).
