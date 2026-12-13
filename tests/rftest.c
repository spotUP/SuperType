/* rftest.c -- host test for rowfall.c: the cubic-out table, the drop, the row order and the end frame */
#include <assert.h>
#include <math.h>
#include <stdio.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned char UBYTE; typedef unsigned long ULONG;
#include "../rowfall.c"

int main(void)
{
    WORD k, i, f, n, yt, end, worst = 0;
    {   /* rfStyle: SGR bold/italic/underline as the console draws them, private and colour sequences leave it */
        static const struct { const char *in; UBYTE st; } t[] = {
            { "a", 0 }, { "\033[1mb", 2 }, { "\033[3mc", 6 }, { "\233" "4md", 7 }, { "\033[22me", 5 },
            { "\033[>1mf", 5 }, { "\033[31;42mg", 5 }, { "\033[mh", 0 }, { "\033[0;1;4mi", 3 }, { "\033[24;23mj", 2 },
            { "\033[0m\033[1;31mk", 2 }, { "\033[0 pl", 2 }, { "\033cm", 2 }, { "\033[0mn", 0 } };
        WORD j;
        UBYTE st = 0;
        for (j = 0; j < (WORD)(sizeof t / sizeof t[0]); j++) {
            const char *p = t[j].in;
            while (*p) st = rfStyle((UBYTE)*p++);
            assert(st == t[j].st);
        }
    }
    {   /* rfRelease: nothing until a press is let go; a held button never ends the hold */
        WORD dn = 0;
        assert(!rfRelease(0, &dn) && !rfRelease(1, &dn) && !rfRelease(1, &dn) && dn == 1);
        assert(rfRelease(0, &dn) == 1);
        dn = 0; assert(!rfRelease(0, &dn) && !rfRelease(0, &dn));
    }
    for (k = 0; k <= RF_DUR2; k++) {   /* table: formula within 1, monotone, 0 to 4096 */
        double p = 1.0 - k / 72.0;
        LONG want = (LONG)floor(4096.0 * (1.0 - p * p * p) + 0.5);
        assert(E[k] - want <= 1 && want - E[k] <= 1);
        if (k) assert(E[k] >= E[k - 1]);
    }
    assert(E[0] == 0 && E[RF_DUR2] == 4096);
    for (yt = 0; yt < 512; yt++) {   /* drop: 8 lines above the window top at the start, 0 at the end, falls only */
        assert(rfDrop(yt, 0) == yt + 8);
        assert(rfDrop(yt, RF_DUR2) == 0);
        for (k = 1; k <= RF_DUR2; k++) {   /* matches the draft's round(y - (y + 8) * (1 - ease)) within 1 */
            double p = 1.0 - k / 72.0, e = 1.0 - p * p * p;
            LONG want = (LONG)floor(yt - (yt + 8) * (1.0 - e) + 0.5), got = yt - rfDrop(yt, k);
            assert(got - want <= 1 && want - got <= 1);
            assert(rfDrop(yt, k) <= rfDrop(yt, k - 1));
        }
    }
    for (n = 1; n <= 400; n++) {   /* end frame = ceil(n * 1.5 + 36); every row landed by then */
        end = rfEnd(n);
        assert(end == (WORD)ceil(n * 1.5 + 36));
        assert(2 * end - RF_GAP3 * (n - 1) >= RF_DUR2);
    }
    /* row order: lines lowest first (yt descending, 1 apart); a moving row never reaches a line already landed */
    n = 120;
    for (f = 1; f <= rfEnd(n); f++) {
        WORD lowMoving = -1, topLanded = 32767;
        for (i = 0; i < n; i++) {
            WORD y = 300 - i, kk = 2 * f - RF_GAP3 * i;
            if (kk <= 0) continue;
            if (kk >= RF_DUR2) { if (y < topLanded) topLanded = y; }
            else { WORD yy = y - rfDrop(y, kk); if (yy > lowMoving) lowMoving = yy; }
        }
        if (lowMoving >= topLanded) worst = 1;
    }
    assert(!worst);
    /* fade: rfMix24 white (l 0) to fg (l 256), exact ends, monotone, at most 1 unit of 255 a gun per level;
       the old 12-bit fade (rfMix, l of 32) moved 17 units of 255 a step, every 2-3 frames: the rough fade */
    {
        static const ULONG fg[] = { 0x000000, 0x0055aa, 0xff8800, 0x123456, 0xfedcba, 0xffffff };
        WORD c, s, l;
        for (c = 0; c < 6; c++) {
            assert(rfMix24(fg[c], 0) == 0xffffff && rfMix24(fg[c], 256) == fg[c]);
            for (l = 1; l <= 256; l++) for (s = 0; s <= 16; s += 8) {
                LONG a = (rfMix24(fg[c], l - 1) >> s) & 255, b = (rfMix24(fg[c], l) >> s) & 255;
                assert(a - b <= 1 && b - a <= 1);
                assert(b <= a);   /* from white down to the gun, never back up */
            }
        }
    }
    /* page step: rfOutDrop is cubic in (the mirror of the fall-in), 0 at rest, dist at the end, falls only */
    for (yt = 1; yt <= 512; yt++) {
        assert(rfOutDrop(yt, 0) == 0 && rfOutDrop(yt, RF_DUR2) == yt);
        for (k = 1; k <= RF_DUR2; k++) {
            double q = k / 72.0;
            LONG want = (LONG)floor(yt * q * q * q + 0.5), got = rfOutDrop(yt, k);
            assert(got - want <= 1 && want - got <= 1);
            assert(rfOutDrop(yt, k) >= rfOutDrop(yt, k - 1));
        }
    }
    /* page step decision: a page that would scroll the window (rows 0..ymax) goes out first */
    assert(!rfPaged(0, 25, 24) && rfPaged(1, 25, 24) && !rfPaged(20, 5, 24) && rfPaged(20, 6, 24) && !rfPaged(24, 1, 24));
    /* hold bar: full at start, empty at end, shrinks only, by at most one byte a frame for w <= frames */
    {
        WORD w, f;
        for (w = 1; w <= 100; w++) {
            assert(rfBar(w, 0, RF_HOLD) == w && rfBar(w, RF_HOLD, RF_HOLD) == 0 && rfBar(w, -1, RF_HOLD) == w);
            for (f = 1; f <= RF_HOLD; f++) {
                WORD x = rfBar(w, f - 1, RF_HOLD), y = rfBar(w, f, RF_HOLD);
                assert(y <= x && x - y <= 1 && y >= 0);
            }
        }
    }
    printf("rftest: ok (SGR style 14 sequences; hold bar 1..100 bytes; fade 257 levels, 1 unit a step; page out cubic in 1..512 lines; ease table 73 entries, drop 0..511 lines, end frames 1..400 rows, no moving row on a landed line)\n");
    return 0;
}
