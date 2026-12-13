/* vtasmtest.c -- vtasm.s (vtDotsA, vtPlotA) against vector.c's C reference, run on a 68000 under vamos:
   every step of the flight, same visible count, same sx for every dot, same sy and plot bytes for shown dots */
#include <exec/types.h>
#include <stdio.h>
#define VT_ASMTEST
static WORD vtUseAsm;
#include "../rasterbars.c"
#include "../vector.c"

static WORD ax[VT_MAXDOTS], ay[VT_MAXDOTS], cx[VT_MAXDOTS], cy[VT_MAXDOTS];
static UWORD ao[VT_MAXDOTS], co[VT_MAXDOTS];
static UBYTE ab[40000], cb[40000];
static int bad;

static void run(WORD x0, WORD x1, WORD top, WORD h, WORD ka, WORD bx0_, WORD bx1_, WORD by1_, UWORD bpr)
{
    ULONG seed = 777;
    WORD n = 0, x, y, f, i, va, vc, na, nc_;
    LONG k;
    vtBegin(x0 + ((x1 - x0 + 1) >> 1), top, h, ka, bx0_, 0, bx1_, by1_);
    for (y = 0; y < h; y++)
        for (x = x0; x <= x1; x++) {
            seed = seed * 1103515245u + 12345u;
            if (((seed >> 16) & 3) == 0) n += vtDot(x, y);
        }
    for (f = 0; f <= VT_STEPS; f++) {
        vtUseAsm = 0; vc = vtProject(f, cx, cy);
        vtUseAsm = 1; va = vtProject(f, ax, ay);
        if (va != vc) { printf("step %d: asm %d shown, C %d\n", f, va, vc); bad++; }
        for (i = 0; i < n; i++)
            if (ax[i] != cx[i] || (cx[i] >= 0 && ay[i] != cy[i])) {
                if (bad++ < 5) printf("step %d dot %d: asm %d,%d C %d,%d\n", f, i, ax[i], ay[i], cx[i], cy[i]);
            }
        for (k = 0; k < sizeof(cb); k++) ab[k] = cb[k] = 0;
        for (i = 0, nc_ = 0; i < n; i++) {   /* vtRun's C plot loop before vtPlotA */
            UWORD o;
            if (cx[i] < 0) continue;
            o = (UWORD)((LONG)cy[i] * bpr) + (UWORD)(cx[i] >> 3);
            cb[o] |= (UBYTE)(0x80 >> (cx[i] & 7));
            co[nc_++] = o;
        }
        na = vtPlotA(cx, cy, ao, ab, n, bpr);
        if (na != nc_) { printf("step %d: plot %d vs %d\n", f, na, nc_); bad++; }
        for (i = 0; i < nc_; i++) if (ao[i] != co[i]) { bad++; break; }
        for (k = 0; k < sizeof(cb); k++) if (ab[k] != cb[k]) { if (bad++ < 5) printf("step %d byte %ld\n", f, k); break; }
    }
    printf("vtasmtest: box %d..%d x 0..%d ka %d bpr %u: %d dots, %s\n", bx0_, bx1_, by1_, ka, bpr, n, bad ? "FAIL" : "same");
}

int main(void)
{
    run(4, 643, 24, 16, 1, 4, 643, 199, 80);       /* hires 640 */
    run(8, 327, 0, 64, 0, 8, 327, 255, 40);       /* lores, page at the top */
    run(0, 1279, 40, 20, 2, 0, 1279, 119, 160);   /* superhires */
    run(100, 400, 60, 30, 1, 150, 300, 90, 80);   /* a tight box: dots leave on every side */
    return bad ? 20 : 0;
}
