/* vector.c -- Vector Text (VECTOR, owner brief 2026-11-30, supertype-drafts/effects.js vectorIn).
 * CARRY text model as rowfall.c: the console prints nothing while the effect runs. Every set pixel of the page
 * (the title and first line, dotmatrix.c mode 6) is a dot in the overlay plane (overlay.c). The cloud spins about
 * Y (9 rad) and X (1.4 rad) and zooms in from 500 behind the screen, all scaled by q = (1 - p)^2. On the last step
 * q is 0, so every dot sits on its own pixel; then the console prints the page (land()) and the overlay goes.
 *
 * Integer only (no floats, no 32-bit divide: -nostdlib has no __divs): rbSin (rasterbars.c, Q10), 16x16
 * multiplies, a perspective reciprocal table. The column and row terms are made once a step, so a dot costs two
 * multiplies. Each step clears only the bytes the previous step set.
 * shortcut: one overlay colour (white to the pen colour), not the draft's per-line hue; ovLines if the owner wants it.
 * Each step is drawn into the hidden one of two overlay planes and shown whole (ovFlip, W237).
 * Where the page is seen larger than 1:1 the screen rows between two page lines get no dot of their own (a black
 * line through the text on the last second of the flight): the plot fills them wherever ink sits on both page
 * lines of a column (vtPlot). The dots are kept column by column for that.
 * shortcut: without chip memory for the second plane the dots are redrawn on display and can flicker.
 */
#ifndef VT_HOST
#include <exec/types.h>
#include <exec/exec.h>
#include <exec/memory.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include "overlay.h"
#include "vbcount.h"
#include "rowfall.h"
#endif
#include "rasterbars.h"
#include "vector.h"

#define VT_EYE 320     /* the draft's focal distance */
#define VT_NEAR 64     /* dots closer to the eye than this are not drawn */
#define VT_RECN 2048   /* rec[] range of eye distances */
#define VT_MAXOFF (2 * VT_MAXDOTS)   /* plotted bytes kept a plane: the dots and the rows filled between them */

#ifdef VT_HOST
#define divu(a, b) ((UWORD)((a) / (b)))
#else
static UWORD divu(__reg("d0") ULONG a, __reg("d1") UWORD b) = "\tdivu.w\td1,d0";   /* quotient < 65536 here */
#endif

/* the tables, AllocMem'd per run by vtRun (not BSS: 38 KB taken by every SuperType run); the host test's are static */
struct VtMem {
    UWORD rec[VT_RECN];   /* 4096 * VT_EYE / d: the perspective scale at eye distance d, Q12 */
    WORD cmap[VT_MAXX], cdx[VT_MAXX], X1[VT_MAXX], ZS[VT_MAXX], ZC[VT_MAXX], YC[VT_MAXH], YS[VT_MAXH];
    WORD dcol[VT_MAXDOTS], drow[VT_MAXDOTS];
    WORD px[VT_MAXDOTS], py[VT_MAXDOTS];
    UWORD off[2][VT_MAXOFF];    /* the bytes set in each of the two overlay planes */
    UBYTE lnk[VT_MAXDOTS];      /* bit 7: the dot before is this column's ink on the page line above; bits 0..6: how
                                   many dots back this page line's ink one column left is (0 none, vtDot) */
    WORD rowx[VT_MAXH], rowd[VT_MAXH];   /* vtDot: per page line, the x and the index of its last dot */
};
#ifdef VT_HOST
static struct VtMem vtHostMem, *vm = &vtHostMem;
#else
static struct VtMem *vm;
#endif
static WORD nd, nc, cxp, ytop, hgt, ka, bx0, by0, bx1, by1;

#if !defined(VT_HOST) || defined(VT_ASMTEST)
/* vtasm.s: the per-dot loops in 68000 asm; field offsets are hard-coded there */
struct VtLoop {
    const WORD *dcol, *drow; WORD *sx, *sy; const UWORD *rec; const WORD *zc, *ys;
    WORD zoe, cxb, bxw, bx0, cyb, byh, by0;
};
WORD vtDotsA(__reg("a0") const struct VtLoop *p, __reg("d0") WORD nd);
WORD vtPlotA(__reg("a0") const WORD *px, __reg("a1") const WORD *py, __reg("a2") UWORD *off, __reg("a3") UBYTE *buf,
             __reg("a4") const UBYTE *lnk, __reg("d0") WORD n, __reg("d1") UWORD bpr, __reg("d2") WORD room);
/* vtasm.s reaches X1[c], ZS[c] and YC[r] at fixed distances from ZC[c] and YS[r]; tests/vttest.c asserts them */
#ifndef VT_ASMTEST
#define vtUseAsm 1   /* tests/vtasmtest.c (make vtasmtest, 68000 under vamos) runs both and compares */
#endif
#endif

void vtBegin(WORD cx, WORD top, WORD h, WORD k, WORD x0, WORD y0, WORD x1, WORD y1)
{
    WORD i;
    nd = nc = 0; cxp = cx; ytop = top; hgt = h > VT_MAXH ? VT_MAXH : h; ka = k;
    bx0 = x0; by0 = y0; bx1 = x1; by1 = y1;
    for (i = 0; i < VT_MAXX; i++) vm->cmap[i] = -1;
    for (i = 0; i < VT_MAXH; i++) vm->rowx[i] = -2;   /* never x - 1 */
    for (i = VT_NEAR; i < VT_RECN; i++) vm->rec[i] = divu((ULONG)VT_EYE << 12, (UWORD)i);   /* fresh memory each run */
}

WORD vtDot(WORD x, WORD yt)
{
    if (nd >= VT_MAXDOTS || x < 0 || x >= VT_MAXX || yt < 0 || yt >= hgt) return 0;
    if (vm->cmap[x] < 0) { vm->cdx[nc] = x - cxp; vm->cmap[x] = nc++; }
    {   /* left link: further back than 127 dots (a page over 127 lines with ink in most) is dropped, that gap stays */
        WORD b = vm->rowx[yt] == x - 1 ? nd - vm->rowd[yt] : 0;
        vm->lnk[nd] = (UBYTE)((nd && vm->dcol[nd - 1] == vm->cmap[x] && vm->drow[nd - 1] == yt - 1 ? 0x80 : 0) |
                              (b > 127 ? 0 : b));
        vm->rowx[yt] = x; vm->rowd[yt] = nd;
    }
    vm->dcol[nd] = vm->cmap[x]; vm->drow[nd++] = yt;
    return 1;
}

/* draft per frame: X = (px - cx) / 2, Y = py - cy, x1 = X cos ay, z1 = X sin ay, y2 = Y cos ax - z1 sin ax,
   s = 320 / (320 + Y sin ax + z1 cos ax + zo), sx = cx + 2 x1 s, sy = cy + y2 s; here dx = 2X is kept whole and
   z1 = dx sin ay >> ka, so lores and interlaced screens (square pixels) do not halve */
#define VT_MINSY 256   /* 1024 = 1, about 15 degrees */
/* every product is rounded to nearest, not floored: a floor takes the rows above the page centre one line further up
   than the rows below it, which left one empty screen row through the text at the centre line (tests/vttest.c seam) */
#define VT_R10(v) (WORD)(((v) + 512) >> 10)
#define VT_R12(v) (WORD)(((v) + 2048) >> 12)
WORD vtProject(WORD f, WORD *sx, WORD *sy)
{
    struct VtMem *m = vm;   /* in a register for the per-dot loop */
    WORD u = VT_STEPS - f, q, cy, sy_, cx, sx_, zo, i, hh = hgt >> 1, n = 0;
    UWORD ay, ax;
    if (u < 0) u = 0;
    q = (WORD)(((LONG)(WORD)(u * u) * (WORD)2322) >> 12);   /* 4096 (u / 85)^2, 0 when landed */
    ay = (UWORD)(((LONG)q * (WORD)23468) >> 12);            /* 9 rad, 16384 a turn */
    ax = (UWORD)(((LONG)q * (WORD)3651) >> 12);             /* 1.4 rad */
    zo = (WORD)(((LONG)q * (WORD)500) >> 12);
    cy = rbSin((UWORD)(ay + 4096)); sy_ = rbSin(ay); cx = rbSin((UWORD)(ax + 4096)); sx_ = rbSin(ax);
    /* near a whole Y turn with a big X tilt the page goes edge-on and every dot lands on one line for a step: keep a minimum Y sine */
    if (sx_ > 512 && sy_ > -VT_MINSY && sy_ < VT_MINSY) sy_ = sy_ < 0 ? -VT_MINSY : VT_MINSY;
    for (i = 0; i < nc; i++) {
        WORD d = m->cdx[i], z1 = (WORD)(((LONG)d * sy_ + (512L << ka)) >> (10 + ka));
        m->X1[i] = VT_R10((LONG)d * cy);
        m->ZS[i] = VT_R10((LONG)z1 * sx_);
        m->ZC[i] = VT_R10((LONG)z1 * cx);
    }
    for (i = 0; i < hgt; i++) {
        WORD d = i - hh;
        m->YC[i] = VT_R10((LONG)d * cx);
        m->YS[i] = VT_R10((LONG)d * sx_);
    }
#if !defined(VT_HOST) || defined(VT_ASMTEST)
    if (vtUseAsm) {   /* vtasm.s vtDotsA: the loop below in registers, two muls.w a dot (vbcc makes each a 32-bit multiply) */
        struct VtLoop p;
        p.dcol = m->dcol; p.drow = m->drow; p.sx = sx; p.sy = sy; p.rec = m->rec + VT_NEAR; p.zc = m->ZC; p.ys = m->YS;
        p.zoe = zo + VT_EYE; p.cxb = cxp - bx0; p.bxw = bx1 - bx0; p.bx0 = bx0;
        p.cyb = ytop + hh - by0; p.byh = by1 - by0; p.by0 = by0;
        return vtDotsA(&p, nd);
    }
#endif
    for (i = 0; i < nd; i++) {   /* the reference the host test (make vttest) runs */
        WORD c = m->dcol[i], r = m->drow[i], dd = m->YS[r] + m->ZC[c] + zo + VT_EYE, k, x, y;
        sx[i] = -1;
        if (dd < VT_NEAR || dd >= VT_RECN) continue;
        k = (WORD)m->rec[dd];
        x = cxp + VT_R12((LONG)m->X1[c] * k);
        y = ytop + hh + VT_R12((LONG)(WORD)(m->YC[r] - m->ZS[c]) * k);
        if (x < bx0 || x > bx1 || y < by0 || y > by1) continue;
        sx[i] = x; sy[i] = y; n++;
    }
    return n;
}

#ifdef VT_HOST
/* the plot, the reference of vtasm.s vtPlotA (tests/vttest.c, tests/vtasmtest.c): every shown dot sets its bit in
   buf (bpr bytes a row) and notes the byte in off[]. A dot linked to the one before (lnk: same column, the page
   line above, both shown) also sets its bit on every screen row between the two; a dot with a left link (the same
   page line's ink one column left, shown) sets every pixel of its screen row between its x and that dot's x. At
   most `room` such filled pixels a call (the caller passes the off[] slots left over after the n dots); past it the
   gaps stay open. Returns the bytes noted. */
WORD vtPlot(const WORD *px, const WORD *py, UWORD *off, UBYTE *buf, const UBYTE *lnk, WORD n, UWORD bpr, WORD room)
{
    WORD i, np = 0, prev = -1, g;
    for (i = 0; i < n; i++) {
        UWORD o, step = bpr;
        UBYTE bit;
        if (px[i] < 0) { prev = -1; continue; }
        o = (UWORD)(py[i] * bpr + (px[i] >> 3)); bit = (UBYTE)(0x80 >> (px[i] & 7));
        buf[o] |= bit; off[np++] = o;
        if ((lnk[i] & 0x80) && prev >= 0) {
            g = prev - py[i];
            if (g < 0) { g = -g; step = (UWORD)-step; }
            if (--g > room) g = room;
            for (room -= g > 0 ? g : 0; g > 0; g--) { o += step; buf[o] |= bit; off[np++] = o; }
        }
        if ((g = lnk[i] & 0x7f) && px[i - g] >= 0) {
            WORD a = px[i - g], b = px[i];
            UWORD row = (UWORD)(py[i] * bpr);
            if (a > b) { b = a; a = px[i]; }
            if (--b - a > room) b = a + room;
            for (room -= b > a ? b - a : 0; a < b; ) { a++; o = (UWORD)(row + (a >> 3)); buf[o] |= (UBYTE)(0x80 >> (a & 7)); off[np++] = o; }
        }
        prev = py[i];
    }
    return np;
}
#endif

#ifndef VT_HOST
void vtRun(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg,
           WORD (*wait)(WORD), void (*land)(void))
{
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    struct ViewPort *vp = &scr->ViewPort;
    struct BitMap sbm;
    PLANEPTR pl;
    WORD xs = cu->cu_XRSize, ys = cu->cu_YRSize, x0 = win->LeftEdge + cu->cu_XROrigin, H = R * ys;
    WORD sw = (scr->Width + 15) & ~15, x1 = x0 + (cu->cu_XMax + 1) * xs - 1, rows = (cu->cu_YMax + 1) * ys;
    WORD T = win->TopEdge + cu->cu_YROrigin - vp->RasInfo->RyOffset, wl = win->LeftEdge, wt = win->TopEdge;
    WORD k = ((vp->Modes & SUPERHIRES) ? 2 : (vp->Modes & HIRES) ? 1 : 0) - ((vp->Modes & LACE) ? 1 : 0);
    WORD f, i, n = 0, np[2] = { 0, 0 }, x, y, t;
    UBYTE *b0;
    struct VtMem *m;
    if (x1 >= sw) x1 = sw - 1;
    if (x1 >= VT_MAXX) x1 = VT_MAXX - 1;
    if (H > VT_MAXH || !(m = vm = AllocMem(sizeof(*vm), MEMF_PUBLIC))) { land(); return; }
    if (!(pl = rfPage(cu, page, pos, len, sw, H, &sbm))) { FreeMem(vm, sizeof(*vm)); land(); return; }
    vtBegin(x0 + ((x1 - x0 + 1) >> 1), r0 * ys, H, k < 0 ? 0 : k, x0, 0, x1, rows - 1);
    for (x = x0; x <= x1; x++) {   /* column by column: ink on the next page line is the next dot (vtPlot's fill) */
        const UBYTE *s = pl + (x >> 3);
        for (y = 0; y < H; y++, s += sbm.BytesPerRow) if (*s & (0x80 >> (x & 7))) n += vtDot(x, y);
    }
    FreeRaster(pl, sw, H);
    /* band: the window's whole text area, the box no dot leaves; the top is in viewport lines */
    if (!n || !ovStartRows(vp, scr->RastPort.BitMap, T, T + rows - 1, OV_SOFT)) { FreeMem(vm, sizeof(*vm)); land(); return; }
    ovDouble();
    b0 = ovBuf;
    fxSync();
    for (t = 0; t <= 2 * VT_STEPS; t = fxNext(t, 2, 2 * VT_STEPS)) {   /* t frames, two a step */
        WORD j = ovBuf != b0;   /* the plane drawn in: its own dot list */
        f = t >> 1;
        vtProject(f, m->px, m->py);
        for (i = 0; i < np[j]; i++) ovBuf[m->off[j][i]] = 0;
        np[j] = vtPlotA(m->px, m->py, m->off[j], ovBuf, m->lnk, n, (UWORD)ovBpr, VT_MAXOFF - n);   /* vtPlot above */
        if (f && (wait(2) || win->LeftEdge != wl || win->TopEdge != wt)) break;
        ovFlip(rfMix(fg, (WORD)(((LONG)f * (WORD)386) >> 10)));   /* f / 85 of the way to the pen colour */
    }
    ovOff();   /* soft overlay: the last frame's dots are not the glyphs' pixels */
    land();
    WaitTOF(); WaitTOF();   /* the console text is on the screen before the overlay goes */
    ovStop();
    FreeMem(vm, sizeof(*vm));
}
#endif
