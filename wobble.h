/* wobble.h -- Sine Wobble effect (WOBBLE): the page wobbles in sideways and settles, see wobble.c */
#ifndef WOBBLE_H
#define WOBBLE_H

#define WB_FRAMES 230   /* frames until the page lands */
#define WB_RUN 200      /* frames until the wobble has run out to zero */
#define WB_MAXS 16      /* largest sideways shift, pixels: the copies cover -WB_MAXS..WB_MAXS */
#define WB_PAD 2        /* largest source row offset, rows: blank rows above and below the page in every copy */

WORD wbShift(WORD y, WORD f);              /* sideways shift of band line y in frame f, -WB_MAXS..WB_MAXS pixels */
WORD wbRow(WORD y, WORD f);                /* source row offset of band line y in frame f, -WB_PAD..WB_PAD */
UWORD wbColour(WORD y, WORD f, UWORD fg);  /* band line y's 12-bit colour: a rainbow that turns into fg */

#ifndef WB_HOST
/* the page (len bytes, pos[i] = (row << 8) | column of byte i or 0xffff) as R console rows from console row r0:
   wobbles in, then the console prints it (land()); also when the overlay or the copies cannot run, or wait() or a
   moved window stops the show. Same contract as rfRun (rowfall.h) */
void wbRun(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg,
           WORD (*wait)(WORD), void (*land)(void));
#endif

#endif
