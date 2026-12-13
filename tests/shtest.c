/* shtest.c -- host test for shatter.c: every glyph flies to its cell, lands once and is home on the last frame */
#include <assert.h>
#include <stdio.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned char UBYTE; typedef unsigned long ULONG;
#include "../rowfall.c"
#include "../shatter.c"

static unsigned long seed = 1;
static WORD rnd(WORD m) { seed = seed * 1103515245UL + 12345UL; return (WORD)((seed >> 16) % m); }

int main(void)
{
    static const WORD ns[] = { 1, 2, 3, 4, 5, 79, 150, 151, 640, 2000, SH_MAX };
    WORD t, i, f, n, end;
    long checks = 0;
    for (t = 0; t < (WORD)(sizeof(ns) / sizeof(ns[0])); t++) {
        n = ns[t]; end = shEnd(n);
        assert(end == (n + 3) / 4 + 38);
        for (i = 0; i < n; i++) {
            /* start on an ellipse round a 640 x 256 text area (as shIn), home anywhere in it */
            WORD sx = rnd(1600) - 480, sy = rnd(900) - 320, hx = rnd(632), hy = rnd(248), x, y, ex, ey, home = 0;
            WORD dx = sx > hx ? sx - hx : hx - sx, dy = sy > hy ? sy - hy : hy - sy;
            assert(shAt(sx, hx, 0, i) == sx && shAt(sy, hy, 0, i) == sy);   /* not moved before it starts */
            for (f = 1; f <= end; f++) {
                x = shAt(sx, hx, f, i); y = shAt(sy, hy, f, i);
                ex = x > hx ? x - hx : hx - x; ey = y > hy ? y - hy : hy - y;
                assert(ex <= dx && ey <= dy);                 /* only ever closer: no overshoot */
                dx = ex; dy = ey;
                if (home) assert(x == hx && y == hy);         /* landed once: stays on its cell */
                home = x == hx && y == hy;
            }
            assert(home);                                     /* on its cell on the last frame */
            checks++;
        }
        /* the last glyph is still in flight half way through the run */
        assert(shAt(-480, 600, end / 2, n - 1) != 600);
    }
    printf("shtest: ok, %ld glyphs land exactly once on their cell by the last frame\n", checks);
    return 0;
}
