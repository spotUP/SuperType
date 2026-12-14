/* vtasmtest.c -- vtasm.s (vtDotsA, vtPlotA) against vector.c's C reference, run on a 68000 under vamos:
   every step of the flight, same visible count, same sx for every dot, same sy and plot bytes for shown dots */
#include <exec/types.h>
#include <stdio.h>
#define VT_ASMTEST
static WORD vtUseAsm;
#include "../rasterbars.c"
#include "../vector.c"

static WORD ax[VT_MAXDOTS], ay[VT_MAXDOTS], cx[VT_MAXDOTS], cy[VT_MAXDOTS];
static UWORD ao[VT_MAXOFF], co[VT_MAXOFF];
static UBYTE ab[40000], cb[40000];
static int bad;

static void run(WORD x0, WORD x1, WORD top, WORD h, WORD ka, WORD bx0_, WORD bx1_, WORD by1_, UWORD bpr, WORD room)
{
    ULONG seed = 777;
    WORD n = 0, x, y, f, i, va, vc, na, nc_, filled = 0;
    LONG k;
    vtBegin(x0 + ((x1 - x0 + 1) >> 1), top, h, ka, bx0_, 0, bx1_, by1_);
    for (x = x0; x <= x1; x++)   /* column by column as vtRun: ink under ink is linked, the plot fills between */
        for (y = 0; y < h; y++) {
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
        nc_ = vtPlot(cx, cy, co, cb, vm->lnk, n, bpr, room < 0 ? VT_MAXOFF - n : room);
        na = vtPlotA(cx, cy, ao, ab, vm->lnk, n, bpr, room < 0 ? VT_MAXOFF - n : room);
        if (nc_ > filled) filled = nc_;
        if (na != nc_) { printf("step %d: plot %d vs %d\n", f, na, nc_); bad++; }
        for (i = 0; i < nc_; i++) if (ao[i] != co[i]) { bad++; break; }
        for (k = 0; k < sizeof(cb); k++) if (ab[k] != cb[k]) { if (bad++ < 5) printf("step %d byte %ld\n", f, k); break; }
    }
    printf("vtasmtest: box %d..%d x 0..%d ka %d bpr %u room %d: %d dots, at most %d bytes plotted, %s\n", bx0_, bx1_, by1_, ka, bpr, room, n, filled, bad ? "FAIL" : "same");
}

int main(void)
{
    run(4, 643, 24, 16, 1, 4, 643, 199, 80, -1);       /* hires 640 */
    run(8, 327, 0, 64, 0, 8, 327, 255, 40, -1);       /* lores, page at the top */
    run(0, 1279, 40, 20, 2, 0, 1279, 119, 160, -1);   /* superhires */
    run(100, 400, 60, 30, 1, 150, 300, 90, 80, -1);   /* a tight box: dots leave on every side */
    run(4, 643, 24, 16, 1, 4, 643, 199, 80, 5);   /* hardly any room: the fill stops, the dots stay */
    return bad ? 20 : 0;
}
