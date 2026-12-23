/* Save states: the whole machine in one block (plans/13-gui.md).
 *
 * All machine state lives in the Saturn struct. A state is a copy of it
 * with this run's host fields (bus functions and their contexts, the page
 * table, code-watch marks, the audio callback, the disc) cleared. Loading
 * copies a state back but keeps the live machine's host fields, and bumps
 * code_gen so recompiled code is checked against memory again.
 *
 * A state file: a 64-byte header (magic "SATSTATE", format version,
 * sizeof(Saturn), the disc's product number and version, the size of the
 * packed data) and the state packed with zlib. A file made by another
 * build of the runtime, for another disc, cut short or damaged is refused
 * with a message and the machine is left as it was.
 */
#ifndef STATE_H
#define STATE_H

#include <stddef.h>
#include <stdint.h>
#include "saturn.h"

#define STATE_VERSION 5u   /* 2: memory speed and division time, 3: instruction fetches (step 18), 4: division copies, unread flags, the DSP's run (step 20), 5: the RAM cartridge (step 23) */

/* The size of a state in memory (sizeof(Saturn)). */
size_t state_size(void);

/* Copy the machine into buf (state_size() bytes), host fields cleared. */
void state_capture(const Saturn *s, void *buf);

/* Make the machine the state in buf; host fields stay this run's. */
void state_restore(Saturn *s, const void *buf);

/* Files. `product` and `version` name the disc (IP.BIN fields); a state
 * is only loaded for the disc it was saved with. Return 0, or -1 with a
 * message in err. */
int state_save_file(const Saturn *s, const char *path, const char *product, const char *version,
                    char *err, int errlen);
int state_load_file(Saturn *s, const char *path, const char *product, const char *version,
                    char *err, int errlen);

#endif
