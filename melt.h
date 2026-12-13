/* melt.h -- Melt and Pour tear-down (MELT/S): the old Shell text melts down out of the window, see melt.c */
#ifndef MELT_H
#define MELT_H

#define MT_MAXD 30   /* latest column start, frames */
#define MT_MAXN 128  /* table length: steps until a column has fallen MT_MAXH lines */
#define MT_MAXH 1024 /* tallest text area melted */

void mtInit(void);                                  /* fills the fall table (mtOff) */
WORD mtOff(WORD n);                                 /* lines a column has fallen after n moving frames (0 at n = 0) */
void mtDelays(UBYTE *dl, WORD cols, WORD (*rnd)(WORD));   /* start frame per column: random walk 0..MT_MAXD, steps of 4 or less */
WORD mtEnd(const UBYTE *dl, WORD cols, WORD h);     /* frames until every column has left an h-line area */

#ifndef MT_HOST
/* 1 = the old text of the window is copied into the overlay plane, which shows it in place: clear the console now,
   then meltRun. 0 = nothing changed (covered window, RTG, interlace, no memory): clear and type plainly */
WORD meltGrab(struct ConUnit *cu, WORD (*rnd)(WORD));
void meltRun(WORD (*wait)(WORD));   /* the columns slide down and heat up; overlay off at the end or on a break */
#endif

#endif
