/* shatter.h -- Shatter and Rebuild effect (SHATTER): the old text blows apart, the new page flies in, see shatter.c */
#ifndef SHATTER_H
#define SHATTER_H

#define SH_MAX 2048   /* pieces: an 80 x 25 text area is 2000 cells */

WORD shEnd(WORD n);   /* frames until all n pieces of a page are home: ceil(n / 4) + 38 */
/* where piece i is on frame f, from s (start) to h (home), cubic out over 36 frames, starting i / 4 frames late */
WORD shAt(WORD s, WORD h, WORD f, WORD i);

#ifndef SH_HOST
/* the text in the window lifts off as one piece per character cell and blows away; the console is cleared (form
   feed) either way, the pieces only when the window is not covered by another one */
void shOut(struct ConUnit *cu, BPTR out, WORD bpen, UWORD fg, WORD (*wait)(WORD));
/* the page as in rfRun (rowfall.h): its glyphs fly in from all sides to their cells, then the console prints it
   (land()); also when the overlay cannot run, or wait() or a moved window stops the show */
void shIn(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg,
          WORD (*wait)(WORD), void (*land)(void));
#endif

#endif
