/* mttest.c -- host test for melt.c: the fall table against the draft's sp += 0.18 / off += sp, the column delays
   and the end frame */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned char UBYTE;
#include "../melt.c"

static unsigned rs = 12345;
static WORD rnd(WORD n) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (WORD)(rs % (unsigned)n); }

int main(void)
{
    WORD n, c, h, t;
    UBYTE dl[MT_COLS];
    double sp = 0, o = 0;
    mtInit();
    assert(mtOff(0) == 0 && mtOff(-3) == 0);
    for (n = 1; n <= MT_MAXN; n++) {   /* draft float model within 1 line, falls only, faster each frame */
        sp += 0.18; o += sp;
        assert(mtOff(n) - o <= 1.0 && o - mtOff(n) <= 1.0);
        assert(mtOff(n) >= mtOff(n - 1));
        if (n > 1) assert(mtOff(n) - mtOff(n - 1) >= mtOff(n - 1) - mtOff(n - 2) - 1);
    }
    assert(mtOff(MT_MAXN) >= MT_MAXH);   /* the tallest area empties inside the table */
    for (t = 0; t < 200; t++) {
        mtDelays(dl, MT_COLS, rnd);
        assert(dl[0] < 16);
        for (c = 0; c < MT_COLS; c++) {
            assert(dl[c] <= MT_MAXD);
            if (c) assert(abs(dl[c] - dl[c - 1]) <= 5);   /* clamped walk of rnd(9) - 4 */
        }
        for (h = 8; h <= MT_MAXH; h += 8) {   /* end frame: every column has left, one frame earlier one has not */
            WORD e = mtEnd(dl, MT_COLS, h), late = 0;
            for (c = 0; c < MT_COLS; c++) { assert(mtOff(e - dl[c]) >= h); if (mtOff(e - 1 - dl[c]) < h) late = 1; }
            assert(late);
            assert(e <= MT_MAXD + MT_MAXN);
        }
    }
    printf("mttest: fall table, delays, end frame OK (200 delay walks, h 8..%d)\n", MT_MAXH);
    return 0;
}
