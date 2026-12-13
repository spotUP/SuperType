/* vttest.c -- host test for vector.c: no dot leaves the window box on any step, and on the last step every dot
   sits exactly on its source pixel (the landed frame equals the console text) */
#include <assert.h>
#include <stdio.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned long ULONG; typedef unsigned char UBYTE;
#include "../rasterbars.c"
#include "../vector.c"

static WORD sx[VT_MAXDOTS], sy[VT_MAXDOTS], wx[VT_MAXDOTS], wy[VT_MAXDOTS];

/* a text area x0..x1, rows 0..rows-1 of the band, the page at band line top, h lines, ink about 1 pixel in 4 */
static void run(WORD x0, WORD x1, WORD rows, WORD top, WORD h, WORD ka)
{
    ULONG seed = 12345;
    WORD n = 0, x, y, f, i, v, least = 32767;
    vtBegin(x0 + ((x1 - x0 + 1) >> 1), top, h, ka, x0, 0, x1, rows - 1);
    for (y = 0; y < h; y++)
        for (x = x0; x <= x1; x++) {
            seed = seed * 1103515245u + 12345u;
            if (((seed >> 16) & 3) == 0 && vtDot(x, y)) { wx[n] = x; wy[n] = top + y; n++; }
        }
    assert(n > 100);
    for (f = 0; f <= VT_STEPS; f++) {
        v = vtProject(f, sx, sy);
        if (v < least) least = v;
        for (i = 0; i < n; i++) {
            if (sx[i] < 0) continue;
            assert(sx[i] >= x0 && sx[i] <= x1 && sy[i] >= 0 && sy[i] < rows);
        }
        if (f == 0) assert(v > 0);
    }
    for (i = 0; i < n; i++) assert(sx[i] == wx[i] && sy[i] == wy[i]);   /* last step: landed */
    printf("vttest: box %d..%d x 0..%d, ka %d: %d dots, at least %d shown per step, landed exact\n",
           x0, x1, rows - 1, ka, n, least);
}

int main(void)
{
    /* vtasm.s hard-codes these distances (bytes from ZC[c] to X1[c] and ZS[c], from YS[r] to YC[r]) */
    assert((char *)vm->ZC - (char *)vm->X1 == 4 * VT_MAXX && (char *)vm->ZC - (char *)vm->ZS == 2 * VT_MAXX);
    assert((char *)vm->YS - (char *)vm->YC == 2 * VT_MAXH);
    run(4, 643, 200, 24, 16, 1);     /* hires 640, the head at text row 3 */
    run(4, 323, 200, 0, 16, 0);      /* lores, the head at the top row */
    run(0, 1279, 256, 240, 16, 2);   /* superhires, the head at the bottom */
    run(2, 641, 400, 100, 32, 0);    /* hires interlaced, tall font */
    puts("vttest: OK");
    return 0;
}
