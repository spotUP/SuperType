/* ovtest.c -- host test for overlay.h ovFits: which screens get the band plane (copper modes on a depth-4 Workbench) */
#include <assert.h>
#include <stdio.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned char UBYTE; typedef unsigned long ULONG;
struct ViewPort; struct BitMap; struct UCopList;
#include "../overlay.h"
#include "../ovrun.h"

#define HIRES 0x8000
#define SHIRES 0x0020

int main(void)
{
    WORD d;
    /* AGA Workbench, PAL hires depth 4 (rig 32): 2x and 4x fetch have the slot, so RASTERBARS, COPPERLETTERS,
       FALLINGROWS run instead of falling back to plain text */
    assert(ovFits(4, HIRES, 3) && ovFits(4, HIRES, 1) && ovFits(4, HIRES, 2));
    assert(ovFits(4, 0, 0));                       /* lores depth 4: 5 planes fit a 1x fetch on any chipset */
    for (d = 1; d <= 3; d++) assert(ovFits(d, HIRES, 0) && ovFits(d, 0, 0));   /* the old depth 1..3 screens stay */
    assert(ovFits(1, SHIRES, 0) && !ovFits(2, SHIRES, 0) && ovFits(3, SHIRES, 1));
    /* still refused: hires depth 4 on a 1x fetch (OCS/ECS, no slot), depth 5+ (colours past 31), depth 0 */
    assert(!ovFits(4, HIRES, 0));
    for (d = 5; d <= 8; d++) assert(!ovFits(d, 0, 3) && !ovFits(d, HIRES, 3));
    assert(!ovFits(0, 0, 0));
    /* interlace scanner band flush with the window borders: a plane pointer on bitmap row 1 is still a band plane */
    assert(ovgFold(320, 320, 1) == 0 && ovgFold(318, 320, 1) == -2 && ovgFold(0, 320, 1) == 0 && ovgFold(-2, 320, 1) == -2);
    assert(ovgFold(320, 320, 0) == 320 && ovgFold(-2, 320, 0) == -2);   /* no interlace: a whole row off stays refused */
    {   /* 24-bit colour split for the AGA LOCT write: high nibbles, low nibbles, 12-bit widening */
        ULONG c;
        assert(ovHi(0x12ab3c) == 0x1a3 && ovLo(0x12ab3c) == 0x2bc);
        for (c = 0; c < 4096; c++) assert(ovHi(ovRgb24((UWORD)c)) == c && ovLo(ovRgb24((UWORD)c)) == c);
        assert(ovRgb24(0xfff) == 0xffffff && ovRgb24(0x000) == 0);
    }
    {   /* SCANNER on AGA (W205): the vtcon paper (26,27,38) under the band shows its exact low nibbles, not 0x112
           again (darker than the shell); the text pen its own; a beam mix colour stays x-is-xx */
        ULONG paper = 0x1a1b26, text = 0xc8c8d4;
        assert(ovHi(paper) == 0x112 && ovLo24(0x112, paper, paper) == 0xab6);
        assert(ovLo24(0xccd, text, paper) == 0x884 && ovLo24(0x112, text, paper) == 0xab6);   /* hidden text: paper */
        assert(ovLo24(0xbfb, text, paper) == 0xbfb && ovLo24(0x4c4, paper, paper) == 0x4c4);
    }
    {   /* SHATTER and VECTOR flicker (W237): ovFlip moves the display to the plane just drawn. The run found in a merged
           list is the band's own, and after the rewrite the list fetches the new plane in the new colour */
        UWORD l[140], a[2 * OV_RUN], b[2 * OV_RUN], *r;
        WORD aga, dep, i, k, n;
        for (aga = 0; aga < 2; aga++) for (dep = 1; dep <= 4; dep++) {
            n = 0;
            l[n++] = 0xe0 + 4 * dep; l[n++] = 0x0002; l[n++] = 0xe2 + 4 * dep; l[n++] = 0x1000;   /* another viewport's */
            l[n++] = 0x4c01; l[n++] = 0xfffe;   /* WAIT */
            k = ovRunSet(a, dep, aga, 0x0c00, 0x0005a128, 0xff8811);
            assert(k == 2 + (1 << dep) + (aga ? 2 + (1 << dep) : 0) && k <= OV_RUN);
            for (i = 0; i < 2 * k; i++) l[n++] = a[i];
            l[n++] = 0x8c01; l[n++] = 0xfffe; l[n++] = 0xffff; l[n++] = 0xfffe;
            r = ovRunFind(l, n / 2, a, k);
            assert(r == l + 6);
            assert(ovRunSet(b, dep, aga, 0x0c00, 0x0007b330, 0x112233) == k);
            assert(!ovRunFind(l, n / 2, b, k));               /* the plane not on display is not found */
            for (i = 0; i < k; i++) r[2 * i + 1] = b[2 * i + 1];
            assert(r[0] == 0xe0 + 4 * dep && r[1] == 0x0007 && r[3] == 0xb330 && r[5] == 0x123);
            assert(!ovRunAt(r, a, k) && ovRunAt(r, b, k));    /* the old plane is off the display: free to draw in */
            assert(l[1] == 0x0002 && l[4] == 0x4c01 && l[6 + 2 * k] == 0x8c01);   /* nothing else touched */
            l[6 + 2 * k - 2] = 0x5001;                        /* a WAIT inside: no match, and no read past the end */
            assert(!ovRunFind(l, n / 2, b, k) && !ovRunFind(l, k - 1, b, k));
        }
    }
    {   /* soft overlay colour leak (depth 8): the XOR must be one plane and land on free pens only */
        UBYTE used[256]; WORD q, k;
        for (q = 0; q < 256; q++) used[q] = q < 20 || q >= 216;        /* a Workbench-like palette: both ends in use */
        k = ovTwinBit(used, 256, 16);
        assert(k >= 0 && !used[16 ^ (1 << k)]);
        for (q = 0; q < 256; q++) assert(!used[q] || !used[q ^ (1 << k)]);   /* no in-use pen turns into another in-use pen */
        used[16 ^ (1 << k)] = 1;                                       /* paper's twin taken: another plane, still free */
        assert(ovTwinBit(used, 256, 16) != k && ovTwinBit(used, 256, 16) >= 0);
        for (q = 0; q < 256; q++) used[q] = 1;                         /* a full palette: no twin, the nearest pen stays */
        assert(ovTwinBit(used, 256, 16) < 0);
        used[0] = 1; used[1] = 0;                                      /* depth 1 */
        assert(ovTwinBit(used, 2, 0) == 0 && ovTwinBit(used, 2, 1) < 0);
        printf("ovtest: soft overlay twin plane keeps every in-use pen off other in-use pens: ok\n");
    }
    printf("ovtest: plane flip finds and rewrites only the band's moves: ok\n");
    printf("ovtest: 24-bit split ok; AGA band shows pens exact ok; depth-4 hires Workbench gets the overlay on AGA 2x/4x fetch, refused on 1x: ok\n");
    return 0;
}
