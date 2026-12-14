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

/* no seam: 128 columns inked on every page line; on no step may one screen row be skipped between two page lines
   in a quarter of the columns (floored products skipped the row above the page centre in up to 104 of 128, the
   owner's black line through the text; steep magnification alone skips a row in 12 at most) */
static void seam(WORD h, WORD ka)
{
    enum { NC = 128 };
    static WORD gap[256];
    WORD c, r, f, y, worst = 0;
    vtBegin(324, 0, h, ka, 4, 0, 643, 231);
    for (r = 0; r < h; r++) for (c = 0; c < NC; c++) vtDot((WORD)(4 + c * 5), r);   /* dot r * NC + c */
    for (f = 0; f <= VT_STEPS; f++) {
        for (y = 0; y < 256; y++) gap[y] = 0;
        vtProject(f, sx, sy);
        for (r = 0; r + 1 < h; r++) for (c = 0; c < NC; c++) {
            WORD i = r * NC + c, j = i + NC, s;
            if (sx[i] < 0 || sx[j] < 0 || sy[i] == sy[j]) continue;
            s = sy[j] < sy[i] ? -1 : 1;
            for (y = sy[i] + s; y != sy[j]; y += s) if (++gap[y] > worst) worst = gap[y];
        }
    }
    printf("vttest: seam, %d lines, ka %d: a row skipped in at most %d of %d columns\n", h, ka, worst, NC);
    assert(worst <= NC / 4);
}

/* no hole: the owner's 640x256 Shell page (24 lines at band line 16), 80 columns inked on every page line, kept
   column by column as vtRun does. On every step each screen row between two page lines of a column must carry that
   column's bit after vtPlot. Without the fill (431725c: one dot a page line, nothing between) the same count is
   printed and must not be 0, or this test proves nothing. */
static void fill(WORD h, WORD ka)
{
    enum { NC = 80, BPR = 82, ROWS = 232 };
    static UBYTE buf[ROWS * BPR], none[VT_MAXDOTS];
    static UWORD off[VT_MAXOFF];
    WORD c, r, f, y, n = 0, pass;
    LONG holes[2] = { 0, 0 }, k;
    vtBegin(324, 16, h, ka, 4, 0, 643, ROWS - 1);
    for (c = 0; c < NC; c++) for (r = 0; r < h; r++) n += vtDot((WORD)(4 + c * 8), r);   /* dot c * h + r */
    assert(n == NC * h);
    for (f = 0; f <= VT_STEPS; f++) {
        vtProject(f, sx, sy);
        for (pass = 0; pass < 2; pass++) {   /* 0: no fill, 1: the fill */
            WORD np;
            for (k = 0; k < (LONG)sizeof(buf); k++) buf[k] = 0;
            np = vtPlot(sx, sy, off, buf, pass ? vm->lnk : none, n, BPR, VT_MAXOFF - n);
            assert(np >= 0 && np <= VT_MAXOFF);
            for (c = 0; c < NC; c++) for (r = 1; r < h; r++) {
                WORD j = c * h + r, i = j - 1, s;
                if (sx[i] < 0 || sx[j] < 0 || sy[i] == sy[j]) continue;
                s = sy[i] < sy[j] ? -1 : 1;
                for (y = sy[j] + s; y != sy[i]; y += s)
                    if (!(buf[y * BPR + (sx[j] >> 3)] & (0x80 >> (sx[j] & 7)))) holes[pass]++;
            }
            for (k = 0; k < np; k++) buf[off[k]] = 0;   /* off[] names every byte set: the erase leaves nothing */
            for (k = 0; k < (LONG)sizeof(buf); k++) assert(!buf[k]);
        }
    }
    printf("vttest: fill, %d lines, ka %d: %ld rows left open without the fill, %ld with it\n", h, ka, holes[0], holes[1]);
    assert(holes[0] > 0 && holes[1] == 0);
}

/* no open column: the same page, blocks of 8 adjacent inked columns (ink beside ink, as in text), all page lines.
   On every step each screen pixel of a dot's row between it and the same page line's ink one column left must be
   set after vtPlot. Without the row fill (847356f: only the vertical link) the count must not be 0. */
static void cols(WORD h, WORD ka, WORD nb)
{
    enum { BPR = 82, ROWS = 232 };
    static UBYTE buf[ROWS * BPR], vonly[VT_MAXDOTS];
    static UWORD off[VT_MAXOFF];
    WORD c, r, f, x, n = 0, pass, nc = (WORD)(nb * 8);
    LONG holes[2] = { 0, 0 }, k;
    vtBegin(324, 16, h, ka, 4, 0, 643, ROWS - 1);
    for (c = 0; c < nc; c++) for (r = 0; r < h; r++) n += vtDot((WORD)(4 + (c >> 3) * (640 / nb) + (c & 7)), r);
    assert(n == nc * h);
    for (k = 0; k < n; k++) vonly[k] = (UBYTE)(vm->lnk[k] & 0x80);
    for (f = 0; f <= VT_STEPS; f++) {
        vtProject(f, sx, sy);
        for (pass = 0; pass < 2; pass++) {   /* 0: vertical fill only, 1: both */
            WORD np;
            for (k = 0; k < (LONG)sizeof(buf); k++) buf[k] = 0;
            np = vtPlot(sx, sy, off, buf, pass ? vm->lnk : vonly, n, BPR, VT_MAXOFF - n);
            assert(np >= 0 && np <= VT_MAXOFF);
            for (c = 0; c < nc; c++) for (r = 0; r < h; r++) {
                WORD j = c * h + r, i = j - h, s;
                if (!(c & 7) || sx[i] < 0 || sx[j] < 0 || sx[i] == sx[j]) continue;
                s = sx[i] < sx[j] ? -1 : 1;
                for (x = sx[j] + s; x != sx[i]; x += s)
                    if (!(buf[sy[j] * BPR + (x >> 3)] & (0x80 >> (x & 7)))) holes[pass]++;
            }
            for (k = 0; k < np; k++) buf[off[k]] = 0;
            for (k = 0; k < (LONG)sizeof(buf); k++) assert(!buf[k]);
        }
    }
    printf("vttest: cols, %d lines, ka %d: %ld pixels left open between adjacent columns without the row fill, %ld with it\n",
           h, ka, holes[0], holes[1]);
    assert(holes[0] > 0 && holes[1] == 0);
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
    seam(16, 1); seam(16, 0);   /* hires non-laced (the owner's 640x256), laced */
    fill(24, 1); fill(16, 1); fill(24, 0);   /* 3 and 2 Topaz lines non-laced, 3 laced */
    cols(24, 1, 10); cols(16, 1, 16); cols(24, 0, 10);   /* 80 and 128 columns, under VT_MAXDOTS */
    puts("vttest: OK");
    return 0;
}
