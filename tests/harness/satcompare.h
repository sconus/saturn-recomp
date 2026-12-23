/* Compare two Saturn machines after a run, field by field; used by the
 * Saturn and disc test harnesses (plans/04, plans/05). */
#ifndef SATCOMPARE_H
#define SATCOMPARE_H

#include "../../runtime/saturn/saturn.h"

/* Returns the number of differences (0 = identical) and describes the
 * first ones in msg. fa/fb: whether each run finished. */
int sat_compare(const Saturn *sa, int fa, const Saturn *sb, int fb, char *msg, int len);

#endif
