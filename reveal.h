/* reveal.h -- REVEAL=<style>: the ways a page of text appears in the console, see reveal.c */
#ifndef REVEAL_H
#define REVEAL_H

extern const char rvHelp[];        /* every style with one line of help, for the usage text */
WORD rvFind(const UBYTE *name);    /* style number for a name in any case (0 = TYPE, the human typist), -1 unknown */
void rvSeen(const char *s);        /* pen escapes written to the console outside the pages (BLACK) */
extern WORD rvStyle;               /* the style rvRun shows; set from rvFind */

/* shows one laid-out page (dotmatrix.c lay(): len bytes, pos[i] = (row << 8) | column of byte i or 0xffff when it
   draws nothing) as R rows from the cursor row, its first byte at column c0; xmax = the console's last
   column. Glyphs are drawn by cursor position through say(); then the cursor goes back to the page start and land()
   writes the page itself, so the console ends as plain output leaves it. wait(frames) nonzero stops the show. */
void rvRun(const UBYTE *page, const UWORD *pos, WORD len, WORD c0, WORD R, WORD xmax,
           void (*say)(const char *, LONG), WORD (*wait)(WORD), void (*land)(void));

/* the chipset styles: rvFind numbers them from RV_CHIP on and dotmatrix.c chipRun shows them (rvRun shows such a
   number as INSTANT, the way out when the copper cannot be used). Style RV_CHIP + k: k below RV_BLIT uses the
   copper alone, from RV_BLIT on the blitter brings the page in */
#define RV_CHIP 32
#define RV_BLIT 8
/* copper style k at frame f: how beam line y of the page's H lines shows (yr = the line inside its text row of ry
   lines, row = that row). Returns the text pen's colour as 0..256 from background to pen colour, 257 = white;
   *x = the part of the line's width that shows in 1/256, negative: counted from the right edge */
WORD rvChip(WORD k, WORD f, WORD y, WORD yr, WORD row, WORD H, WORD *x);
WORD rvChipFrames(WORD k, WORD H, WORD ry);   /* the frame at which rvChip shows every line plainly */

#endif
