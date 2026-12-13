/* barrel.h -- Barrel Roll effect (BARRELROLL/S): the page unrolls from a cylinder, see barrel.c */
#ifndef BARREL_H
#define BARREL_H

#define BR_R 14       /* cylinder radius, lines */
#define BR_END 150    /* last frame */

WORD brEdge(WORD y0, WORD yEnd, WORD f);   /* the cylinder's middle line at frame f (0..BR_END), band rows */
/* band row y at cylinder middle edge: the page row it shows (y0..yEnd-1) or -1 (blank); *l = shade toward bg of 32,
   -1 when y is above the cylinder (plain text colour) */
WORD brSrc(WORD y, WORD y0, WORD yEnd, WORD edge, WORD *l);

#ifndef BR_HOST
/* the page (len bytes, pos[i] = (row << 8) | column of byte i or 0xffff) as R console rows from console row r0:
   unrolls in, then the console prints it (land()); also when the overlay cannot run, or wait() or a moved window
   stops the show */
void brRun(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg, UWORD bg, WORD lp,
           WORD (*wait)(WORD), void (*land)(void));
#endif

#endif
