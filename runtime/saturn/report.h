/* Why is the screen black? (plans/14-speed-black-screens.md, part C)
 *
 * The front end feeds this every frame. When a program shows no picture
 * (display off, or one flat colour) for 10 seconds, it names the most
 * likely reason in one short line for the "NO PICTURE" note, and writes a
 * longer report: where each CPU spends its time (with the code there),
 * BIOS calls we do not provide, CD block commands refused, reads and
 * writes to nothing, CPU errors and the display registers.
 *
 * Plain C, no SDL: the checks call it directly.
 */
#ifndef REPORT_H
#define REPORT_H

#include <stdio.h>
#include "saturn.h"

#define REPORT_SPOTS 16          /* busiest addresses kept per CPU */

typedef struct {
    uint32_t frames;             /* frames seen since boot */
    uint32_t dark;               /* frames in a row with no picture */
    uint32_t dark_total;
    uint32_t flat;               /* the colour of the last flat frame */
    uint8_t  last_off;           /* the last dark frame had the display off */
    uint8_t  noted;              /* the note was raised (dark long enough) */
    uint8_t  pad[2];
    uint32_t spot_pc[2][REPORT_SPOTS], spot_n[2][REPORT_SPOTS];
    uint32_t samples[2];
} Report;

/* the note comes after this many dark frames: 10 seconds */
#define REPORT_DARK_FRAMES(pal) ((pal) ? 500u : 600u)

void report_reset(Report *r);
/* Where the CPUs are now: call often (the front end does after every run
 * chunk, about 70 times a frame). */
void report_sample(Report *r, const Saturn *s);
/* After each frame, with the picture just made. Returns 1 the first time
 * the screen has been dark long enough for the note. */
int  report_frame(Report *r, const Saturn *s, const Vdp2Frame *f);
/* The screen is dark now and has been for 10 seconds. */
int  report_dark_now(const Report *r, const Saturn *s);

/* The most likely reason, short (for the note, upper case, at most 40
 * characters) and long (one sentence). Either may be NULL. */
enum { RR_NONE, RR_CPU_ERROR, RR_BIOS, RR_CD, RR_DISPLAY_OFF, RR_FLAT };
int  report_reason(const Report *r, const Saturn *s, char *shrt, size_t ns, char *lng, size_t nl);

/* The whole report; extra (may be NULL) is added at the end, for what the
 * program built on the runtime knows (recompiled or interpreted code). */
void report_write(const Report *r, const Saturn *s, FILE *f, const char *extra);

#endif
