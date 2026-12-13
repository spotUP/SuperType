/* copperletters.h -- Copper Letters (COPPERLETTERS/S): raster bars inside the typed letters, see copperletters.c */
#ifndef COPPERLETTERS_H
#define COPPERLETTERS_H

#ifndef CL_HOST
/* 1 when the effect runs in this console (planar screen of depth 1..4, not interlaced; the text pen is measured from the
   bitmap): the band plane is allocated and its copper list is on */
WORD clStart(struct ConUnit *cu);
void clFrame(WORD fade, WORD d);    /* once per tick, d real frames since the last: the bars moved */
void clStop(void);                  /* idempotent: list off, colours back, plane freed */
void clNote(const char *f, LONG a, LONG b);   /* a line in the debug file while the effect runs (none: nothing) */
#endif

/* the colour math, plain C so tests/cltest.c checks it on the host */
void clBars(WORD f, WORD rows, WORD *centre);   /* bakes the 3 laser ramps once; the bar centres (band lines) of frame f */
UWORD clMix12(UWORD a, UWORD b, WORD t);   /* a to b per 4-bit channel, t 0..32 */
UWORD clColour(WORD j, const WORD *centre, WORD fade, UWORD fg);   /* band line j, 12-bit; fade 0..32 to fg */
/* slots: value words of the first rows moves to reg after the move to mark; returns how many found (may be < rows) */
WORD clScan(UWORD *w, WORD max, UWORD mark, UWORD reg, WORD rows, UWORD **slot);
/* count[pen] += pixels in byte columns b0..b1 (caller zeroes count; rows 0 only picks); *bg the most frequent pen, returns the next most frequent or -1 */
WORD clPens(UBYTE **pl, WORD depth, WORD bpr, LONG off, WORD rows, WORD b0, WORD b1, LONG *count, WORD *bg, LONG cell);
WORD clTwo(const LONG *count, WORD n, WORD *bg);   /* one cell: the glyph pen, *bg the paper; -1 unless two pens */
WORD clMeasure(UBYTE **pl, WORD depth, WORD bpr, LONG off, WORD rows, WORD b0, WORD b1, LONG cell, WORD *bg);   /* one area, fresh count, depth <= 4 */
void clFill(UBYTE *d, WORD bpr, WORD rows, WORD x0, WORD x1);   /* pixels x0..x1 set on all rows of a band plane */

#endif
