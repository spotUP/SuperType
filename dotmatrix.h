/* dotmatrix.h -- Dot Matrix Printer effect (PRINTER) and Scanner Beam (SCANNER), Mask text model on the pen method,
   see dotmatrix.c; its page layout also feeds Falling Rows (FALLINGROWS, rowfall.c) and Sine Wobble (WOBBLE, wobble.c) */
#ifndef DOTMATRIX_H
#define DOTMATRIX_H

/* 1 when the effect can run in this console (planar screen, text pen 1..31); wait(frames) waits at SPEED and
   returns nonzero when the show must stop (Ctrl-C, Ctrl-D) */
WORD dmChip(struct ConUnit *cu);   /* the copper can mask the text pen of this console */
WORD dmStart(struct ConUnit *cu, BPTR out, WORD (*wait)(WORD frames), WORD mode, WORD tp);   /* mode 0 PRINTER, 1 FALLINGROWS, 2 SCANNER, 3 BARRELROLL, 4 WOBBLE, 5 SHATTER, 6 VECTOR, 7 REVEAL (reveal.c); tp: the text pen measured before the clear (rfProbe, rfPaper its paper), -1 none */
WORD dmPut(UBYTE c);     /* one byte of text: buffered into the current page; 0 = effect over, type normally */
void dmFlush(void);      /* print the buffered page now and reveal it */
void dmStop(WORD drop);  /* idempotent end: mask off, cursor back on; drop discards unprinted text (Ctrl-C) */
void conCursor(BPTR out, WORD off);   /* console cursor off (1) or on (0); shared with CARRIERS (sprites.c) */

#endif
