/* cracktro.h -- Cracktro Takeover (CRACKTRO), an intro on its own screen before the text, see cracktro.c */
#ifndef CRACKTRO_H
#define CRACKTRO_H

/* pure parts, host-tested in tests/cttest.c */
WORD ctStar(WORD x, WORD s, WORD w);        /* star x after a step of s pixels left, wrapped into 0..w-1 */
WORD ctCharX(WORD i, WORD f, WORD w);       /* left edge of scroller character i at scroll frame f */
WORD ctCharY(WORD x, WORD f, WORD mid);     /* top line of a scroller character at x: mid + 30 * sin */
WORD ctEase(WORD d, WORD h);                /* h * (d / 36)^2 for d 0..36, the slide offset */
WORD ctMsg(UBYTE *d, WORD max, const UBYTE *name, const UBYTE *s, LONG n);   /* scroller text, its length */

#ifndef CT_HOST
/* the whole intro for file name: 1 = Control-C broke it (screen closed), 0 = ran to the end, -1 = cannot run here
   (RTG or non-planar display, chip memory short, no screen); in every case the caller types the text plainly */
WORD ctRun(const UBYTE *name);
#endif

#endif
