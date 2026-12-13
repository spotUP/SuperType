/* rowfall.h -- Falling Rows effect (FALLINGROWS): every pixel row of a page falls into place, see rowfall.c */
#ifndef ROWFALL_H
#define ROWFALL_H

#define RF_GAP3 3   /* row start gap, half frames (1.5 frames) */
#define RF_DUR2 72  /* fall time, half frames (36 frames) */

WORD rfDrop(WORD yt, WORD k);   /* lines above its place a row with page line yt is, k half frames into its fall */
WORD rfEnd(WORD n);             /* frames until all n rows have landed: ceil(n * 1.5 + 36) */
WORD rfEase(WORD k);            /* cubic out, k half frames 0..72 -> 0..4096 (shared with shatter.c) */
WORD rfOutDrop(WORD dist, WORD k);   /* page step: lines a row dist above the window bottom has dropped, cubic in */
WORD rfPaged(WORD ycp, WORD R, WORD ymax);   /* 1 = an R-row page from cursor row ycp would scroll: page step first */
ULONG rfMix24(ULONG fg, WORD l);   /* 0xRRGGBB from white (l 0) to fg (l 256) */
#define RF_HOLD 250   /* page step: frames the full page stays readable before it falls out (5 s PAL) */
WORD rfRelease(WORD pressed, WORD *down);   /* button edge: 1 once a press (pressed != 0, *down set) is let go */
WORD rfBar(WORD w, WORD f, WORD frames);   /* hold bar: bytes of w left f frames into a hold of frames */
/* one page byte through the SGR reader: the soft style (FSF_UNDERLINED 1, FSF_BOLD 2, FSF_ITALIC 4) the console draws
   the next glyph in; state carries across pages as the console's does */
UBYTE rfStyle(UBYTE c);
extern WORD rfClick;   /* CLICK: 1 = the page step waits for the left mouse button instead of RF_HOLD */

#ifndef RF_HOST
/* the page's glyphs drawn in the console font at their cells into a new sw x H one-plane chip bitmap bm (row 0 = the
   page's first line, x = screen x); NULL when out of chip memory, else FreeRaster(result, sw, H) when done */
PLANEPTR rfPage(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD sw, WORD H, struct BitMap *bm);
/* the page (len bytes, pos[i] = (row << 8) | column of byte i or 0xffff when it draws nothing) as R console rows
   from console row r0: falls in, then the console prints it (land()); also when the overlay cannot run, or wait()
   or a moved window stops the show */
void rfRun(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg,
           WORD (*wait)(WORD), void (*land)(void));
/* page step: the window's rows (every pixel not in the background pen) fall out of its bottom in the overlay; the
   console is cleared (clear()) once the overlay shows them; 1 = wait() stopped it */
WORD rfOut(struct ConUnit *cu, UWORD fg, WORD (*wait)(WORD), void (*clear)(void));
UWORD rfMix(UWORD fg, WORD l);   /* 12-bit colour from white (l 0) to fg (l 32) */
extern WORD rfPaper;
WORD rfProbe(struct ConUnit *cu);   /* measure the text pen from the window's pixels while it still has text; the last pen found, -1 none */
#endif

#endif
