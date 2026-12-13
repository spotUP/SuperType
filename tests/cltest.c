/* cltest.c -- host check of the Copper Letters colour math (copperletters.c, CL_HOST) */
#include <stdio.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned int ULONG;   /* 32 bits as on the Amiga: clPens reads plane longs */ typedef unsigned char UBYTE;
#define CL_HOST
#define LASER_HOST
#define RB_HOST
#include "../rasterbars.c"
#include "../copperletters.c"
#include "../laser.c"

static int bad;
/* clPens adds to count: a fresh count per measure */
static WORD clPens0(UBYTE **pl, WORD depth, WORD bpr, LONG off, WORD rows, WORD b0, WORD b1, LONG *count, WORD *bg, LONG cell)
{
    WORD i;
    for (i = 0; i < 16; i++) count[i] = 0;
    return clPens(pl, depth, bpr, off, rows, b0, b1, count, bg, cell);
}
static void eq(const char *what, UWORD got, UWORD want)
{
    if (got != want) { printf("FAIL %s: %03x, want %03x\n", what, got, want); bad = 1; }
}

int main(void)
{
    WORD c[BARS], j, far = -1, k, ok;
    clBars(0, 200, c);
    eq("ramp centre is white", ramps[0][LASER_OR_WORDS / 2], 0xfff);
    eq("red ramp edge is black", ramps[0][0], 0x000);
    eq("bar centre is white", clColour(c[0], c, 0, 0x8a4), 0xfff);
    for (j = 0; j < 200 && far < 0; j++) {
        for (ok = 1, k = 0; k < BARS; k++) if (j - c[k] > -31 && j - c[k] < 31) ok = 0;
        if (ok) far = j;
    }
    if (far < 0) { printf("FAIL no line far from the bars\n"); bad = 1; }
    else eq("far from the bars: half the text colour", clColour(far, c, 0, 0x8a4), 0x452);
    eq("fade 32 is the text colour", clColour(c[1], c, 32, 0x8a4), 0x8a4);
    eq("mix12 half way", clMix12(0x000, 0xfff, 16), 0x888);
    for (j = 0; j < 640; j++) { clBars(j, 200, c); for (k = 0; k < BARS; k++) if (c[k] < 0 || c[k] >= 200) { printf("FAIL centre %d out of band\n", c[k]); bad = 1; j = 640; break; } }
    { WORD lo = 200, hi = -1; for (j = 0; j < 4096; j++) { clBars(j, 198, c); for (k = 0; k < BARS; k++) { if (c[k] < lo) lo = c[k]; if (c[k] > hi) hi = c[k]; } }
      if (lo > 1 || hi < 196) { printf("FAIL sweep %d..%d does not cover band 0..197\n", lo, hi); bad = 1; } }
    {   /* bars move smoothly: every frame some bar moves, and no bar jumps more than 4 lines (200-line band) */
        WORD p[BARS], still = 0, jump = 0;
        clBars(0, 200, p);
        for (j = 1; j < 1000; j++) {
            WORD moved = 0;
            clBars(j, 200, c);
            for (k = 0; k < BARS; k++) {
                WORD m = c[k] > p[k] ? c[k] - p[k] : p[k] - c[k];
                if (m) moved = 1;
                if (m > jump) jump = m;
                p[k] = c[k];
            }
            if (!moved) still++;
        }
        if (still || jump > 4) { printf("FAIL choppy bars: %d still frames, biggest jump %d lines\n", still, jump); bad = 1; }
    }
    {   /* merged list (depth 4): band mark 0xf2, then only 2 of 3 band lines carry the colour move (third clipped) */
        UWORD l[] = { 0x1a2, 0x111, 0x0f2, 0x0000, 0x0f0, 0x0000, 0x100, 0x5200, 0x1a2, 0x0aaa,
                      0x2c01, 0xff00, 0x1a2, 0x0bbb, 0xffff, 0xfffe }, *sl[3];
        eq("merged list short of band lines: found slots still painted", (UWORD)clScan(l, 8, 0xf2, 0x1a2, 3, sl), 2);
        eq("first slot is the move after the mark", *sl[0], 0xaaa);
        eq("second slot", *sl[1], 0xbbb);
        eq("no mark: no slots", (UWORD)clScan(l + 4, 4, 0xf6, 0x1a2, 3, sl), 0);
    }
    {   /* plain letters below row 0 in a vtcon Shell (unit cursor frozen at 0, 0): every band row is set, whatever the cursor says */
        UBYTE b[4 * 24]; WORD r, i;
        for (i = 0; i < (WORD)sizeof(b); i++) b[i] = 0;
        clFill(b, 4, 24, 4, 27);
        for (r = 0; r < 24; r++) {
            eq("band row has the text area set, left edge masked", b[4 * r], 0x0f);
            eq("band row middle", b[4 * r + 1] & b[4 * r + 2], 0xff);
            eq("band row right edge masked", b[4 * r + 3], 0xf0);
        }
        b[0] = 0; clFill(b, 4, 1, 2, 5);
        eq("one byte wide: both edges masked", b[0], 0x3c);
    }
    {   /* vtcon Shell: the unit says pen 1, the text is drawn in pen 5 on paper 2; the bitmap decides (depth 4, 2 rows) */
        UBYTE p0[8], p1[8], p2[8], p3[8], *pl[4]; LONG n[16]; WORD i, bg;
        pl[0] = p0; pl[1] = p1; pl[2] = p2; pl[3] = p3;
        for (i = 0; i < 8; i++) { p0[i] = 0; p1[i] = 0xff; p2[i] = 0; p3[i] = 0; }   /* all paper 2 */
        p0[5] = 0x18; p1[5] = 0xe7; p2[5] = 0x18;                                 /* 2 pixels of pen 5 in row 1 */
        p0[6] = 0x80; p1[6] = 0xff;                                               /* 1 pixel of pen 3 */
        p0[4] = 0xff; p1[4] = 0;                                                  /* pen 1 outside the columns asked */
        eq("text pen is the most used pen that is not the paper", (UWORD)clPens0(pl, 4, 4, 0, 2, 1, 3, n, &bg, 0), 5);
        eq("paper pen", (UWORD)bg, 2);
        eq("paper pixels", (UWORD)n[2], 45); eq("text pixels", (UWORD)n[5], 2); eq("columns outside are not counted", (UWORD)n[1], 0);
        p0[5] = 0; p1[5] = 0xff; p2[5] = 0; p0[6] = 0;
        eq("blank window: no text pen", (UWORD)clPens0(pl, 4, 4, 0, 2, 1, 3, n, &bg, 0), 0xffff);
        p0[6] = 0xc0; p1[6] = 0x3f; p2[6] = 0xc0; p3[6] = 0xc0;   /* ROM cursor: 2 pixels of pen 13 (2 ^ 15) */
        eq("cursor only: no text pen", (UWORD)clPens0(pl, 4, 4, 0, 2, 1, 3, n, &bg, 64), 0xffff);
        eq("cursor pen counted past one cell", (UWORD)clPens0(pl, 4, 4, 0, 2, 1, 3, n, &bg, 1), 13);
        p0[5] = 0x01; p1[5] = 0xfe;                              /* 1 pixel of pen 1 beside the cursor */
        eq("cursor skipped, the text pen taken", (UWORD)clPens0(pl, 4, 4, 0, 2, 1, 3, n, &bg, 64), 1);
    }
    {   /* W212: a window in front (DOpus button bank, pen 3 fill) covers the right of the Shell's box; the Shell's text
           is pen 1 on paper 0. Measured over the whole box the bank's pen won; measured over the Shell's visible part
           (bytes 0..2 of rows 0 and 1) then picked with rows 0, the text pen wins */
        UBYTE p0[8], p1[8], *pl[2]; LONG n[16]; WORD i, bg;
        pl[0] = p0; pl[1] = p1;
        for (i = 0; i < 8; i++) { p0[i] = 0; p1[i] = 0; }
        p0[0] = 0x81; p0[4] = 0x18;                                     /* 4 pixels of text pen 1, rows 0 and 1 */
        p0[3] = p1[3] = p0[7] = p1[7] = 0xff;                           /* the bank: pen 3, byte 3 */
        eq("whole box: the bank's pen", (UWORD)clPens0(pl, 2, 4, 0, 2, 0, 3, n, &bg, 0), 3);
        for (i = 0; i < 16; i++) n[i] = 0;
        clPens(pl, 2, 4, 0, 1, 0, 2, n, &bg, 0);                         /* visible part, row 0 */
        clPens(pl, 2, 4, 4, 1, 0, 2, n, &bg, 0);                         /* visible part, row 1 */
        eq("visible parts summed: the Shell's text pen", (UWORD)clPens(pl, 2, 4, 0, 0, 0, -1, n, &bg, 0), 1);
        eq("visible parts summed: text pixels", (UWORD)n[1], 4);
    }
    {   /* BLACK COLOUR=RAINBOW on vtcon: the rainbow's pen is the first glyph's, read from its own cell (W241-B) */
        LONG n[32]; WORD i, bg = -1;
        for (i = 0; i < 32; i++) n[i] = 0;
        n[1] = 50; n[9] = 14;
        eq("rainbow pen is the glyph's pen in its cell", (UWORD)clTwo(n, 32, &bg), 9);
        eq("the cell's paper", (UWORD)bg, 1);
        n[9] = 0;
        eq("blank cell: no pen yet", (UWORD)clTwo(n, 32, &bg), 0xffff);
        n[9] = 14; n[4] = 3;
        eq("cell caught between old and new text: no pen yet", (UWORD)clTwo(n, 32, &bg), 0xffff);
    }
    puts(bad ? "cltest: FAIL" : "cltest: PASS (laser ramp, OR-bars, fade, band)");
    return bad;
}
