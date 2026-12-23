/* Building a game from a dropped disc (plans/13-gui.md): the launcher
 * runs scripts/mkapp.sh from its kit as a child process, reads the
 * "STEP n/6 WHAT" lines it prints for the TV, and when it is done moves
 * the app and its cover into the library. Plain C (POSIX), no SDL.
 */
#ifndef BUILD_H
#define BUILD_H

#include "library.h"
#include <stdio.h>
#include <sys/types.h>

enum { BUILD_IDLE, BUILD_RUNNING, BUILD_DONE, BUILD_FAILED };
/* why a build cannot start */
enum { BUILD_OK, BUILD_NO_DISC, BUILD_NO_CC, BUILD_NO_SDL, BUILD_NO_KIT, BUILD_ERROR };

typedef struct {
    int   state;
    int   step, steps;            /* STEP n/steps seen so far */
    char  what[64];               /* the step's text */
    char  err[200];               /* why it failed (one line, upper case) */
    Game  g;                      /* the game being built */
    char  out[1100];              /* ROOT/Build: mkapp's output and objects */
    char  log_path[1200];
    FILE *log;
    pid_t pid;
    int   fd;                     /* the child's output, non-blocking */
    char  part[512];              /* a line not finished yet */
    size_t npart;
    long long started_ms;
} Build;

/* Can games be built here? BUILD_OK, BUILD_NO_CC (Apple's Command Line
 * Tools are not installed) or BUILD_NO_SDL (no SDL3 in the kit or from
 * Homebrew).
 * SATURN_RECOMP_CC / SDL3_PREFIX in the environment override (checks). */
int  build_tools(const char *kit);

/* Start building `disc` (a .cue, .iso or .bin). Reads its IP.BIN for the
 * name, then runs KIT/scripts/mkapp.sh. Returns BUILD_OK or why not,
 * with a message in b->err. `frames`: how long pass 1 runs (0: 600). */
int  build_start(Build *b, const Library *l, const char *kit, const char *disc, unsigned frames);

/* Read what the child printed; when it has ended, install the game.
 * Returns b->state. */
int  build_poll(Build *b, long long now_ms);

/* Stop a running build (the launcher is quitting). */
void build_cancel(Build *b);

#endif
