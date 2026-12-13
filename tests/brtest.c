/* brtest.c -- host test for barrel.c: the row and shade tables against the draft's float math, the edge, the mapping */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned char UBYTE;
#include "../barrel.c"

int main(void)
{
    WORD d, f, y, l, s, y0, h, e, prev;
    for (d = -BR_R; d <= BR_R; d++) {   /* tables: the draft formulas, rounded */
        double t = (double)d / BR_R;
        assert(OFF[d + BR_R] == (WORD)lround(-BR_R - d + BR_R * (asin(t) + 1.5708)));
        assert(abs(L[d + BR_R] - (WORD)lround(32 * 0.85 * t * t)) <= 1);
        if (d > -BR_R) assert(OFF[d + BR_R] >= OFF[d + BR_R - 1]);
    }
    assert(OFF[0] == 0 && OFF[2 * BR_R] == 16);
    for (y0 = 0; y0 <= 64; y0 += 32) for (h = 8; h <= 1024; h *= 2) {
        WORD yEnd = y0 + h;
        prev = -32768;
        for (f = 0; f <= BR_END; f++) {   /* edge: the draft's float edge floored, rising */
            e = brEdge(y0, yEnd, f);
            assert(e == (WORD)floor(y0 - BR_R + (h + BR_R * 2.6) * f / 150 + 1e-9));
            assert(e >= prev); prev = e;
            for (y = 0; y < yEnd; y++) {
                s = brSrc(y, y0, yEnd, e, &l);
                if (s < 0) continue;
                assert(s >= y && s >= y0 && s < yEnd);
                assert(y - e <= BR_R);
                if (y - e < -BR_R) assert(s == y && l == -1);
            }
        }
        assert(brEdge(y0, yEnd, 0) == y0 - BR_R);
        for (y = 0; y < yEnd; y++) {   /* frame 0: nothing unrolled below the cylinder; last frame: the page as it is */
            if (y > y0) assert(brSrc(y, y0, yEnd, y0 - BR_R, &l) < 0);
            s = brSrc(y, y0, yEnd, brEdge(y0, yEnd, BR_END), &l);
            assert(s == (y >= y0 ? y : -1) && l == -1);
        }
    }
    printf("brtest: ok\n");
    return 0;
}
