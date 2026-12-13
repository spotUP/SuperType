/* fxtest.c -- host test for fxstep.h: an effect on a machine too slow for its steps skips steps and keeps its length
   (W245: SCANNER, MELT, WOBBLE, BARRELROLL, VECTOR ran steps x step cost on the A500). The clock below is supertype.c
   tick() and wait(): a tick ends on the next frame and credits the real frames since the last one. */
#include <assert.h>
#include <stdio.h>
typedef short WORD; typedef int LONG;
#include "../fxstep.h"

static LONG credit, now, last, speed;   /* now in 1/100 frames */
static void tick(void)
{
    LONG v, d;
    now += 100 - now % 100;
    v = now / 100; d = v - last > 50 ? 50 : v - last;
    if (d < 1) d = 1;
    last = v; credit += d * speed;
}
static void wait(WORD fr) { while (credit < fr * 100) tick(); credit -= fr * 100; }

/* frames the effect takes when a step costs cost/100 frames; old: every step drawn, as before W245 */
static LONG run(WORD first, WORD st, WORD end, LONG cost, WORD old, WORD *drawn)
{
    WORD f, lastF = 0;
    now = last = credit = 0; *drawn = 0;
    for (f = first; f <= end; f = old ? f + st : fxAhead(&credit, f, st, end)) {
        assert(!*drawn || f > lastF);
        lastF = f; ++*drawn; now += cost;
        wait(st);
    }
    assert(old || lastF == end);   /* the landed step is always drawn */
    return now / 100;
}

int main(void)
{
    static const struct { const char *name; WORD first, end, unit; } e[] = {   /* unit: frames a step */
        { "BARRELROLL", 0, 150, 1 }, { "WOBBLE", 1, 230, 1 }, { "VECTOR", 0, 85, 2 }, { "SCANNER 200 lines", 0, 197, 1 } };
    static const LONG cost[] = { 50, 250, 550, 1150 };
    WORD i, c, d0, d1; LONG a, b, want;
    speed = 100;
    for (i = 0; i < 4; i++) for (c = 0; c < 4; c++) {
        /* VECTOR counts steps of 2 frames: the same loop in frames */
        WORD u = e[i].unit, first = e[i].first * u, end = e[i].end * u;
        want = end - first + u;
        a = run(first, u, end, cost[c], 1, &d0);
        b = run(first, u, end, cost[c], 0, &d1);
        printf("%-18s step cost %2d.%d frames: before %4d frames (%d drawn), after %4d (%d drawn), intended %d\n",
            e[i].name, (int)(cost[c] / 100), (int)(cost[c] % 100 / 10), (int)a, d0, (int)b, d1, (int)want);
        if (cost[c] < 100) assert(a == b && d0 == d1);             /* a fast machine: every step drawn, unchanged */
        else assert(b <= want + 2 * (cost[c] / 100 + 1) && b >= want - u);   /* at most two late steps over */
        if (cost[c] > 100 * u) assert(a > b);
    }
    {   /* time left below a whole step stays for the next one */
        LONG cr = 250;
        assert(fxAhead(&cr, 4, 2, 64) == 8 && cr == 50);
        assert(fxAhead(&cr, 8, 2, 64) == 10 && cr == 50);
        cr = 100000; assert(fxAhead(&cr, 10, 1, 64) == 64);
        assert(fxAhead(&cr, 64, 1, 64) == 65);
    }
    printf("fxtest: OK\n");
    return 0;
}
