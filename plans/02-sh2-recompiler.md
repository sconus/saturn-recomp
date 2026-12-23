# Step 2: SH-2 static recompiler (single CPU)

Status: done, not committed (Serge said "Yes, do step 2"). First built in a cloud
session that was lost before anything was pushed; rebuilt on the Mac on
2026-11-30 together with step 1.

## Goal

Turn an SH-2 program image into C that does exactly what the interpreter
does, and prove it by running every test program both ways and comparing
the whole machine state.

## What gets built

1. **Recompiler** (`recomp/sh2recomp.c`, CLI `sh2recomp`). Input: a
   program image, its load address and one or more entry points. Output:
   one C file. It knows the SH-2 and nothing about any particular program.
2. **Code discovery.** Follow the flow of control from the entry points:
   both sides of conditional branches, delay slots, call targets and the
   address after each call, the address after TRAPA and SLEEP (where an
   RTE or an interrupt comes back to).
   - Literal pools: the target of every PC-relative `mov.w`/`mov.l` is
     marked as data, and linear decoding stops if it runs into data.
   - Indirect jumps: a small constant tracker follows `mov #imm`,
     `mov.l @(disp,PC)`, `mova`, `mov` and `add #imm` within a straight run
     of code, so `mov.l @(disp,PC),rN ; jsr @rN` gets a static target.
   - Jump tables: a `jmp`/`jsr` whose target is unknown, after a `mova`
     in the same run, reads the table of 32-bit addresses at the `mova`
     address while the entries look like code in the image; a `braf` after
     a `mova` does the same with 16-bit offsets from the `braf`.
3. **C emission.** Code is split into basic blocks. Blocks linked by
   ordinary branches (not calls) form one C function, so loops are plain
   `goto`s. Every block start is in a sorted table `address -> function`,
   and each function starts with a `switch` on the PC to jump to the right
   block. Each instruction is emitted as readable C with the original
   address, opcode and disassembly in a comment.
4. **Runtime** (`runtime/recomp/rc_runtime.[ch]`). The dispatcher looks up
   the PC in the table and calls the function. Calls, returns and computed
   jumps go back to the dispatcher. An address with no recompiled code
   runs in the interpreter one instruction at a time and is logged (each
   address once), so a second recompile pass can pick it up.
5. **Exactness rules** (so the comparison can be exact):
   - Delay slots: the branch target, the T bit decision and PR are
     settled before the slot instruction runs, as in the interpreter.
   - Cycles are counted per instruction with the same numbers as the
     interpreter, including taken/not-taken branch costs.
   - An access that would be misaligned is checked before the instruction
     (or before the branch, for a delay slot) changes anything; the
     recompiled code then hands that one instruction to the interpreter,
     which raises the address error exactly as it always does. Illegal
     opcodes and illegal delay slots are handed over the same way.
     TRAPA, RTE and SLEEP are recompiled.
   - Backward branches check a cycle budget and return to the dispatcher
     when it runs out (the hook step 3's scheduler will use).
6. **Differential harness** (`tests/harness/difftest.c`). For each test
   program: assemble, recompile, compile the C, then run the program in
   the interpreter and in the recompiled code from the same start state,
   and compare all registers, SR, MAC, PR, PC, the cycle count, the sleep
   flag and all 1 MB of memory. A program may also state with
   `; RECOMP fallback=N` how many addresses it is allowed to run in the
   interpreter; the default is 0, which also checks that discovery found
   all the code.

## Test programs

- All step 1 instruction tests (`tests/sh2/`).
- Larger hand-written programs in `tests/recomp/`, also checked against
  their own EXPECT lines in the interpreter: nested loops (bubble sort),
  recursion and calls through literal pools, a 32-bit jump table, a
  `braf` offset table, an exception-heavy program, a checksum over a
  buffer with `mac.w` and division.
- Generated programs (`tools/genprog`): random but valid programs with
  arithmetic on all registers, memory traffic, loops, calls and forward
  branches, from fixed seeds, compared only differentially.

## How the checks are proven

`scripts/breaks.sh` copies the tree to a scratch folder for each break,
applies one deliberate change, runs `scripts/check.sh` there and counts
real `FAIL` lines. Every break must give at least one. Breaks cover the
recompiler (wrong flags, slot order, cycles, literal addresses, missing
discovery), the runtime (dispatcher), and the harness itself (state
comparison, memory comparison).

## Exit criteria

- All step 1 programs and all larger and generated programs give
  identical state recompiled and interpreted, with no fallbacks except
  where a test says so.
- Every deliberate break is caught; the real tree passes.
- Clean build with `-Wall -Wextra`, generated C included.
- Nothing committed until Serge says "Commit ...".

## Result (2026-12-01)

`scripts/check.sh`: 122 PASS, 0 FAIL, no compiler warnings (generated C
included). About 11 seconds on the Mac.

- 36 step 1 programs, 9 larger hand-written programs and 12 generated
  programs (seeds 1-12) all end in identical state interpreted and
  recompiled: registers, SR, MAC, PR, PC, cycle count and all 1 MB of RAM.
- Larger programs: bubble sort, recursive fibonacci/factorial, a 32-bit
  jump table, a braf offset table, trapa system calls, a mac.w checksum
  with division, misaligned accesses (also in delay slots), delay-slot
  corner cases, and a computed jump the recompiler cannot see.
- Discovery found every piece of code in every program except where a
  test says otherwise: the three exception tests from step 1 (the handler
  returns into the middle of a block) and the computed jump. Those run in
  the interpreter and are logged, as planned.
- The generated programs have 264-486 instructions each and use 1-9 jump
  tables each; all tables were found and no indirect jump was left
  unresolved.

### Deliberate breaks (both steps), `scripts/breaks.sh`

36 breaks, each in a fresh scratch copy; all 36 caught.

| Break | FAIL lines |
|---|---|
| interpreter: ADDC drops the carry | 13 |
| interpreter: DIV1 computes Q wrong | 20 |
| table: SWAP.W pattern collides with NEGC | 4 |
| table: SHLR16 has a wrong (unused) pattern | 1 |
| assembler: branch displacement off by one | 34 |
| assembler: mov.l/mova ignore the PC rounding | 76 |
| interpreter: delay slot is skipped | 51 |
| interpreter: misaligned long reads do not fault | 1 |
| interpreter: MAC.W saturation forgets MACH bit 0 | 2 |
| table: taken BT costs one cycle too few | 1 |
| interpreter: mov.w @Rm,Rn zero-extends | 5 |
| interpreter: RTE restores SR and PC swapped | 17 |
| a test file is removed (coverage notices) | 1 |
| a test expectation is wrong | 2 |
| a test never reaches sleep | 2 |
| a compiler warning | 1 |
| recompiler: ADDC drops the carry | 8 |
| recompiler: bt/s decides after the slot | 5 |
| recompiler: PR written after the slot | 1 |
| recompiler: taken branch one cycle short | 20 |
| recompiler: slot PC-relative load uses the branch address | 1 |
| recompiler: no jump-table discovery | 13 |
| recompiler: no braf-table discovery | 1 |
| recompiler: no constant tracking for jsr/jmp | 13 |
| recompiler: no alignment check on loads | 2 |
| runtime helper: DIV1 Q wrong | 4 |
| runtime helper: MAC.W forgets MACH bit 0 | 1 |
| recompiler: RTE does not mask SR | 1 |
| recompiler: NEGC ignores the borrow | 7 |
| recompiler: mov @Rm+,Rm also increments | 1 |
| dispatcher: lookup off by one | 57 |
| dispatcher: handed-over instruction never runs (hang) | 4 |
| harness: memory not compared | 1 |
| harness: cycles not compared | 1 |
| harness: fallback limit not checked | 2 |
| test: computed jump allowed one fallback too few | 1 |

Gaps the breaks found, and fixed before the final run: a table pattern
with no hand-checked encoding (now every form has one); a dispatcher bug
that made a run hang instead of fail (the harness now gives a FAIL after
20 seconds); a fallback check no test could trip (the harness self-test
now covers it, and the computed-jump test exercises real fallbacks).

### Decisions made along the way

- A bt/s or bf/s that is not taken still runs its slot as a delay slot
  (so a branch in that slot is a slot-illegal exception either way).
- Functions are the connected groups of blocks joined by ordinary
  branches; calls, returns and computed jumps go through the dispatcher.
  No code is duplicated.
- Misaligned accesses, illegal opcodes and illegal slots are handed to the
  interpreter for one instruction instead of being recompiled, so the
  exception rules live in one place.

### Follow-ups

- The step 1 follow-ups still stand (saved PC for address errors,
  PC-relative loads in a delay slot, `mov.l Rm,@-Rn` with n == m).
- A second recompile pass that reads the fallback log.
- Jump-table shapes beyond the two simple ones (bounds-checked tables,
  tables of offsets from the table itself).
- Tested with Apple clang only; gcc is not on the Mac.
