/* vector.h -- Vector Text (VECTOR): the title and first line fly in as a spinning dot cloud, see vector.c */
#ifndef VECTOR_H
#define VECTOR_H

#define VT_STEPS 85     /* animation steps, 2 frames each (3.4 s PAL); step VT_STEPS is the landed text */
#define VT_MAXDOTS 2048 /* dots kept; more ink than that still lands as text, it only misses the flight */
#define VT_MAXX 1280    /* screen x range of the dots (SuperHires width) */
#define VT_MAXH 256     /* page lines */

/* the projection, host-testable: dots at screen x and page line yt (0..h-1, overlay row top + yt), centre x cx,
   ka = log2 of the pixel width-to-height ratio (hires 1), clip box x0..x1, y0..y1 in overlay rows */
void vtBegin(WORD cx, WORD top, WORD h, WORD ka, WORD x0, WORD y0, WORD x1, WORD y1);
WORD vtDot(WORD x, WORD yt);                 /* 1 = kept */
WORD vtProject(WORD f, WORD *sx, WORD *sy);  /* step f: each dot's place, sx -1 when clipped; the dots shown */

#ifndef VT_HOST
/* same contract as rfRun (rowfall.h): the page flies in as dots, then the console prints it (land()); also when
   the overlay cannot run, or wait() or a moved window stops the show */
void vtRun(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg,
           WORD (*wait)(WORD), void (*land)(void));
#endif

#endif
