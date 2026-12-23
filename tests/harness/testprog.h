/* Shared helpers for the test runners: a 1 MB RAM bus and loading of test
 * programs written for tools/sh2asm.
 *
 * Test program header lines:
 *   ; TEST    short description
 *   ; EXPECT  key=value ...    (r0-r15 sr gbr vbr mach macl pr pc t s q m
 *                               cycles mem8[a] mem16[a] mem32[a]; values and
 *                               addresses may be numbers or labels)
 *   ; ENTRY   label            extra entry point for the recompiler
 *                               (for example an exception handler)
 *   ; RECOMP  fallback=N       the recompiled run may meet at most N
 *                               addresses it has no code for
 *   ; SLAVE   label            two-CPU program: the slave starts here
 *                               (EXPECT keys with an "s." prefix are the
 *                               slave's registers). On the Saturn machine
 *                               it is the reset vector SSHON uses.
 *   ; SATURN  [options]        runs on the Saturn machine (step 4):
 *                               pad1=BITS|none pad2=BITS|none
 *                               blank=PERIOD,LINES,VBLANK_LINE
 *   ; DISC    [options]        booted from a disc through the HLE BIOS
 *                               (step 5); the program is the first-read
 *                               file, loaded at its .base:
 *                               stackm=ADDR stacks=ADDR name=FILE.BIN
 *                               fill=NAME:SIZE[:FN] (more files on the disc)
 *                               mode2 (track 1 in mode 2, step 10)
 *                               stream=NAME:SECTORS:CHANNELS[:FN]
 *                               audio=SECTORS (an audio track; repeatable)
 *   ; RECOMP  changed=N        the recompiled run must meet at least N
 *                               addresses whose code changed in RAM
 *   ; VDP2    [options]        picture test (step 6): a SATURN program
 *                               (same options) whose final picture is
 *                               checked against PIXEL lines and the
 *                               reference picture ref/NAME.png
 *   ; PIXEL   x,y=RRGGBB ...   expected colours, worked out by hand
 *                               (VDP2 and PIXEL only with the ';' in the
 *                               first column)
 *   ; M68K    FILE ADDRESS     sound test (step 9): a SATURN program with a
 *                               68000 program (FILE, next to the test,
 *                               assembled by tools/m68kasm) placed in work
 *                               RAM at ADDRESS for the SH-2 to copy into
 *                               sound RAM
 *   ; SOUND   first=L,R L,R ...   sound test: the output from the first
 *                               sample that is not silent must start with
 *                               these values (worked out by hand), and the
 *                               whole output must match ref/NAME.wav
 *                               (M68K and SOUND only with the ';' in the
 *                               first column)
 */
#ifndef TESTPROG_H
#define TESTPROG_H

#include <stdint.h>
#include "../../runtime/sh2/sh2.h"
#include "../../tools/sh2asm/sh2asm.h"

#define TEST_RAM_SIZE 0x100000u
#define TEST_RAM_MASK 0x0FFFFFu
#define TEST_STEP_LIMIT 1000000
#define TEST_CYCLE_LIMIT 20000000u

typedef struct {
    uint8_t mem[TEST_RAM_SIZE];
} TestRam;

void test_bus_init(SH2Bus *bus, TestRam *ram);

typedef struct {
    char       name[128];
    char       desc[160];
    char      *src;
    SH2AsmOut  asmout;
    uint32_t   start;
    uint32_t   entries[32];
    int        nentries;
    int        max_fallback;    /* -1 if not given */
    int        has_slave;
    uint32_t   slave_start;
    char       expect[4096];    /* all EXPECT text joined by spaces */
    int        is_saturn;
    char       saturn_opts[256];
    int        is_disc;
    char       disc_opts[256];
    int        min_changed;     /* 0 if not given */
    int        is_vdp2;
    int        npixels;
    struct { unsigned x, y; uint32_t rgb; } pixels[128];
    int        is_sound;
    char       m68k_file[256];  /* "" if none */
    uint32_t   m68k_addr;
    int        nsounds;
    int16_t    sounds[64][2];   /* expected from the first sound on */
} TestProg;

/* Read and assemble. Returns 0 on success, otherwise writes a message. */
int  testprog_load(TestProg *t, const char *path, char *err, int errlen);
void testprog_free(TestProg *t);

/* Copy the image into RAM and set up the CPU the way every test starts. */
void testprog_setup(const TestProg *t, SH2 *c, const SH2Bus *bus, TestRam *ram);

/* Check EXPECT lines against the master c, the slave s (may be NULL) and
 * memory. Returns the number of mismatches; describes the first ones in
 * msg. */
int  testprog_check(const TestProg *t, const SH2 *c, const SH2 *s, const uint8_t *mem, char *msg, int msglen);

/* The same, reading memory through a function (any address). */
typedef uint8_t (*TestPeek)(const void *ctx, uint32_t addr);
int  testprog_check_fn(const TestProg *t, const SH2 *c, const SH2 *s, TestPeek peek, const void *ctx,
                       char *msg, int msglen);

/* Read the whole file. */
char *read_text_file(const char *path);

#endif
