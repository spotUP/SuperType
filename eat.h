/* eat.h -- Basic Screen Eat (EAT/S): a cruncher eats the Shell text, then a decrunch, see eat.c */
#ifndef EAT_H
#define EAT_H

/* the eat walk: row-major from the top left to the cursor (erow, ecol), exclusive */
struct EatPos { WORD row, col, cols, erow, ecol; };

WORD eatSpan(struct EatPos *p, WORD k, WORD *r, WORD *c);   /* next run of at most k cells in one row: its start, its length (0 = done) */
void eatGrid(struct EatPos *p, WORD w, WORD h, WORD xs, WORD ys); /* the walk over a w x h pixel text area, never the unit's cursor */
WORD eatChunk(WORD cells);                                  /* cells a frame so the eat lasts about 100 frames, at least 3 */
WORD eatEnd(WORD beam, WORD top, WORD next, WORD band);      /* first screen line past the border stripes */

#ifndef EAT_HOST
WORD eatRun(struct ConUnit *cu, BPTR out, WORD (*wait)(WORD frames));   /* the whole effect, then the console is clear; 0 = no overlay, nothing done */
void eatStop(void);                                                     /* idempotent: list off, colour 0 back to the stock value */
#endif

#endif
