/* wbtest.c -- host check of the Sine Wobble shift, row and colour math (wobble.c, WB_HOST) */
#include <stdio.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned long ULONG; typedef unsigned char UBYTE;
#define CL_HOST
#define LASER_HOST
#define WB_HOST
#define RB_HOST
#include "../rasterbars.c"
#include "../copperletters.c"
#include "../laser.c"
#include "../wobble.h"
#include "../wobble.c"

int main(void)
{
    WORD y, f, s, r, maxs = 0, bad = 0, moved = 0;
    for (f = 0; f <= WB_FRAMES; f++)
        for (y = 0; y < 512; y++) {
            s = wbShift(y, f); r = wbRow(y, f);
            if (s < -WB_MAXS || s > WB_MAXS) { printf("FAIL shift %d at y %d f %d\n", s, y, f); bad = 1; }
            if (r < -WB_PAD || r > WB_PAD) { printf("FAIL row %d at y %d f %d\n", r, y, f); bad = 1; }
            if (f >= WB_RUN && (s || r)) { printf("FAIL not run out: y %d f %d shift %d row %d\n", y, f, s, r); bad = 1; }
            if (f >= WB_RUN && wbColour(y, f, 0x9ab) != 0x9ab) { printf("FAIL colour %03x at y %d f %d\n", wbColour(y, f, 0x9ab), y, f); bad = 1; }
            if (s < 0) s = -s;
            if (s > maxs) maxs = s;
            if (f < 20 && s) moved = 1;
        }
    if (!moved) { printf("FAIL no shift in the first 20 frames\n"); bad = 1; }
    if (maxs < 14) { printf("FAIL largest shift %d, want 14..16\n", maxs); bad = 1; }
    if (bad) printf("wbtest FAILED\n");
    else printf("wbtest OK: shift within +-%d (max %d), row within +-%d, run out to zero at frame %d\n", WB_MAXS, maxs, WB_PAD, WB_RUN);
    return bad;
}
