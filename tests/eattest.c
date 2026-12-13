/* host self-check of the Basic Screen Eat walk (eat.c eatSpan, eatChunk): run with make eattest */
#include <stdio.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG;
#ifndef EAT_HOST
#define EAT_HOST
#endif
#include "../eat.c"

static int bad;
static unsigned char seen[200][160];

/* walk a cols x rows window with the cursor at (erow, ecol): every cell before it eaten exactly once, none after,
   runs stay in one row, the whole eat ends within about 100 frames */
static void walk(WORD cols, WORD erow, WORD ecol)
{
    struct EatPos p;
    WORD r, c, len, i, k, frames = 0, total = (WORD)(erow * cols + ecol);
    for (r = 0; r < 200; r++) for (c = 0; c < 160; c++) seen[r][c] = 0;
    p.row = 0; p.col = 0; p.cols = cols; p.erow = erow; p.ecol = ecol;
    k = eatChunk(total);
    for (;;) {
        WORD left = k, got = 0;
        while (left > 0 && (len = eatSpan(&p, left, &r, &c)) > 0) {
            if (c + len > cols) { printf("FAIL %dx%d: run past the row end at %d,%d len %d\n", cols, erow, r, c, len); bad++; }
            for (i = 0; i < len; i++) seen[r][c + i]++;
            left -= len; got += len;
        }
        if (!got) break;
        if (++frames > 200) { printf("FAIL %dx%d: no end\n", cols, erow); bad++; return; }
    }
    if (frames > 101) { printf("FAIL %d cells took %d frames\n", total, frames); bad++; }
    for (r = 0; r <= erow; r++) for (c = 0; c < cols; c++) {
        int want = r < erow || c < ecol;
        if (seen[r][c] != want) { printf("FAIL %dx%d cursor %d,%d: cell %d,%d eaten %d times\n", cols, erow, erow, ecol, r, c, seen[r][c]); bad++; return; }
    }
}

/* rig 32 under vtcon: window interior 624 x 198 (box y 28..225), cell 8x8, the unit's cursor 0,0; the old text must
   still be eaten: the walk covers rows 0..23 and 78 columns, all but the last cell */
static void grid(void)
{
    struct EatPos p;
    eatGrid(&p, 624, 198, 8, 8);
    if (p.cols != 78 || p.erow != 23 || p.ecol != 77) { printf("FAIL eatGrid 624x198: cols %d end %d,%d\n", p.cols, p.erow, p.ecol); bad++; }
    if ((LONG)p.erow * p.cols + p.ecol < 1) { printf("FAIL eatGrid: empty eat range\n"); bad++; }
    walk(p.cols, p.erow, p.ecol);
    eatGrid(&p, 2000, 16, 8, 8);
    if (p.cols != 160 || p.erow != 1) { printf("FAIL eatGrid caps at 160 columns: %d rows %d\n", p.cols, p.erow); bad++; }
    eatGrid(&p, 7, 7, 8, 8);
    if (p.cols || p.erow || p.ecol) { printf("FAIL eatGrid smaller than a cell: %d %d,%d\n", p.cols, p.erow, p.ecol); bad++; }
    eatGrid(&p, 80, 16, 0, 0);
    if (p.cols != 10 || p.erow != 1) { printf("FAIL eatGrid no cell size: %d %d\n", p.cols, p.erow); bad++; }
}

/* W252: the stripes fill the border to the bottom of the display, not only the window's lines */
static void border(void)
{
    if (eatEnd(312, 44, 0, 200) != 268) { printf("FAIL eatEnd PAL: %d\n", eatEnd(312, 44, 0, 200)); bad++; }
    if (eatEnd(262, 44, 0, 190) != 218) { printf("FAIL eatEnd NTSC: %d\n", eatEnd(262, 44, 0, 190)); bad++; }
    if (eatEnd(312, 44, 220, 200) != 218) { printf("FAIL eatEnd runs into the screen below\n"); bad++; }
    if (eatEnd(312, 44, 150, 200) != 200 || eatEnd(262, 44, 0, 256) != 256) { printf("FAIL eatEnd inside the band\n"); bad++; }
}

int main(void)
{
    border();
    grid();
    walk(80, 24, 0); walk(80, 24, 79); walk(77, 31, 5); walk(160, 60, 159); walk(1, 3, 0); walk(80, 0, 0); walk(80, 0, 9);
    if (eatChunk(0) != 3 || eatChunk(300) != 3 || eatChunk(301) != 4 || eatChunk(2000) != 20) { printf("FAIL eatChunk\n"); bad++; }
    printf(bad ? "eattest: %d FAILED\n" : "eattest: all passed\n", bad);
    return bad != 0;
}
