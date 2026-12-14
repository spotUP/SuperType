/* waitrow.h -- the CWAIT line for a screen row, shared by overlay.c and dotmatrix.c (host-safe: dmtest) */
#ifndef WAITROW_H
#define WAITROW_H

/* the CWAIT line for screen row y: a UCopList wait takes a ViewPort row on LACE too and graphics halves it into the
   field line itself (Happy Cursor piccopper.h, rig tested). y >> lace halved it twice: on a laced screen the band sat
   at half its height and each pair of beam lines shared one field line, so the second wait set ran late and the
   colours moved right (owner, PAL hires laced 640x512x8). The even row of a laced pair: one wait set per field line */
#define waitRow(y, lc) ((WORD)((y) & ~(lc)))   /* a macro: no code in a header (SuperType runs from its first byte) */

#endif
