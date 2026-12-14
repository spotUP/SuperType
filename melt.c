/* melt.c -- Melt and Pour (MELT/S, draft supertype-drafts/effects.js meltOut). Window tier.
 * Before the Shell is cleared, the old text of the window is copied out of the screen bitplanes into the overlay
 * plane (overlay.c), so it still shows while the console clears underneath. Then every character column slides
 * down at its own start frame and speed (blitter copies from a saved copy of the grab), and the copper heats the
 * colour toward orange lower in the window. When every column has left the window the overlay goes off and the new
 * text types as plain console text.
 *
 * Text pixels are the pixels whose pen differs from the console's background pen: per screen plane, the plane is
 * ORed in where the background pen has a 0 bit and ORed in inverted where it has a 1 bit.
 * shortcut: the melt shows one colour (the text pen's); multi-coloured old text melts in that colour.
 * shortcut: the draft's pour-in of the new page is not done; the new text types as normal console text.
 * shortcut: the cover check reads the layer's ClipRects (obscured, V33 name lobs) under Forbid without LockLayer; upgrade if a window
 *   moving at that instant shows a wrong grab.
 * Only V33 calls (overlay.c, BltBitMap, AllocRaster, GetRGB4); V39 GetBitMapAttr only for the RTG check.
 */
#ifndef MT_HOST
#include <exec/types.h>
#include <exec/exec.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include "overlay.h"
#include "vbcount.h"
#include "rowfall.h"
extern struct GfxBase *GfxBase;
#endif
#include "melt.h"

#define MT_COLS 256

static WORD off[MT_MAXN + 1];

/* draft: sp += 0.18 a frame, off += sp; in 16.16 fixed point, 11796 = 0.18 * 65536 */
void mtInit(void)
{
    LONG acc = 0, sp = 0;
    WORD n;
    off[0] = 0;
    for (n = 1; n <= MT_MAXN; n++) { sp += 11796; acc += sp; off[n] = (WORD)((acc + 32768) >> 16); }
}

WORD mtOff(WORD n) { return n <= 0 ? 0 : off[n > MT_MAXN ? MT_MAXN : n]; }

/* draft: d starts at rnd(16), then d = clamp(0, 30, d + rnd(9) - 4) per column */
void mtDelays(UBYTE *dl, WORD cols, WORD (*rnd)(WORD))
{
    WORD c, d = rnd(16);
    for (c = 0; c < cols; c++) {
        dl[c] = (UBYTE)d;
        d += rnd(9) - 4;
        if (d < 0) d = 0;
        if (d > MT_MAXD) d = MT_MAXD;
    }
}

WORD mtEnd(const UBYTE *dl, WORD cols, WORD h)
{
    WORD c, n = 1, e = 0;
    while (n < MT_MAXN && off[n] < h) n++;
    for (c = 0; c < cols; c++) if (dl[c] + n > e) e = dl[c] + n;
    return e;
}

#ifndef MT_HOST
static struct ConUnit *mcu;
static struct BitMap sbm, obm;   /* the saved grab, and a 1-plane view of ovBuf */
static PLANEPTR src;
static WORD sw, H, X0, XS, cols, bgReg, built;
static UWORD fg;
static UBYTE dl[MT_COLS];
static WORD was[MT_COLS];

/* every pixel of the text area on screen: no other window or requester covers any of it */
static WORD shown(struct Window *w, WORD x0, WORD y0, WORD x1, WORD y1)
{
    struct ClipRect *cr;
    LONG area = 0;
    Forbid();
    for (cr = w->WLayer->ClipRect; cr; cr = cr->Next) {
        WORD a = cr->bounds.MinX > x0 ? cr->bounds.MinX : x0, b = cr->bounds.MaxX < x1 ? cr->bounds.MaxX : x1;
        WORD c = cr->bounds.MinY > y0 ? cr->bounds.MinY : y0, d = cr->bounds.MaxY < y1 ? cr->bounds.MaxY : y1;
        if (cr->obscured) { area = -1; break; }   /* a hidden part of a smart refresh window */
        if (a <= b && c <= d) area += (LONG)(WORD)(b - a + 1) * (WORD)(d - c + 1);
    }
    Permit();
    return area == (LONG)(WORD)(x1 - x0 + 1) * (WORD)(y1 - y0 + 1);
}

WORD meltGrab(struct ConUnit *cu, WORD (*rnd)(WORD))
{
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    struct BitMap *bm = scr->RastPort.BitMap, pb;
    WORD xs = cu->cu_XRSize, ys = cu->cu_YRSize, T, p, bg = cu->cu_BgPen, ry, w, tp;
    if (GfxBase->LibNode.lib_Version >= 39 && !(GetBitMapAttr(bm, BMA_FLAGS) & BMF_STANDARD)) return 0;   /* RTG */
    /* the pens vtcon really draws with (rfProbe, the text is still there): its unit keeps cu_FgPen/cu_BgPen at 1/0
       while text and paper use pens of its own, so the paper was grabbed as text and the overlay took pen 1's colour */
    tp = rfProbe(cu);
    if (tp < 0 || tp >= (1 << bm->Depth) || rfPaper < 0 || rfPaper >= (1 << bm->Depth)) tp = cu->cu_FgPen; else bg = rfPaper;
    cols = cu->cu_XMax + 1;
    if (cols > MT_COLS) cols = MT_COLS;
    X0 = win->LeftEdge + cu->cu_XROrigin; XS = xs;
    T = win->TopEdge + cu->cu_YROrigin;
    H = (cu->cu_YMax + 1) * ys; w = cols * xs;
    if (H <= 0 || H > MT_MAXH || w <= 0 || X0 < 0 || X0 + w > bm->BytesPerRow * 8 || T < 0 || T + H > bm->Rows) return 0;
    if (!shown(win, X0, T, X0 + w - 1, T + H - 1)) return 0;
    ry = scr->ViewPort.RasInfo->RyOffset;
    if (!ovStartRows(&scr->ViewPort, bm, T - ry, T - ry + H - 1, OV_SOFT)) return 0;
    sw = ovBpr * 8;
    if (!(src = AllocRaster(sw, H))) { ovStop(); return 0; }
    InitBitMap(&sbm, 1, sw, H); sbm.Planes[0] = src;
    InitBitMap(&obm, 1, sw, H); obm.Planes[0] = ovBuf;
    /* one plane at a time as a depth-1 bitmap: the screen's BytesPerRow also steps an interleaved bitmap's rows */
    InitBitMap(&pb, 1, bm->BytesPerRow * 8, bm->Rows);
    for (p = 0; p < bm->Depth; p++) {
        pb.Planes[0] = bm->Planes[p];
        /* minterms: 0xc0 copy B, 0x30 copy not B, 0xe0 B or C, 0xb0 not B or C */
        BltBitMap(&pb, X0, T, &sbm, X0, 0, w, H, (UBYTE)((bg >> p) & 1 ? (p ? 0xb0 : 0x30) : (p ? 0xe0 : 0xc0)), 1, NULL);
    }
    BltBitMap(&sbm, X0, 0, &obm, X0, 0, w, H, 0xc0, 1, NULL);
    WaitBlit();
    { LONG c = GetRGB4(scr->ViewPort.ColorMap, tp); fg = (UWORD)(c < 0 ? 0xfff : c); }
    ovColour(fg);   /* every pen under the overlay shows the text colour: the screen looks the same */
    WaitTOF();
    mcu = cu;
    mtInit();
    mtDelays(dl, cols, rnd);
    return 1;
}

/* a to b by h / 32 per 4-bit channel */
static UWORD mix(UWORD a, UWORD b, WORD h)
{
    UWORD r = 0;
    WORD s, x, y;
    for (s = 0; s <= 8; s += 4) { x = (a >> s) & 15; y = (b >> s) & 15; r |= (UWORD)((x + (((y - x) * h) >> 5)) & 15) << s; }
    return r;
}

/* the overlay colour over the background pen goes from the text colour (top) to 0xf60 (bottom), times lv / 32;
   colours over other pens stay the text colour. Two lines per step */
static void heat(WORD lv)
{
    struct UCopList *u;
    WORD i, r, n = 1 << ovDepth, k = (H + 1) >> 1;
    LONG acc = 0;
    WORD row = 0;
    if (bgReg < 0) return;
    if (!built) {   /* one list, its row colours poked in place after (W245); bgReg out of the header: the scan's first */
        if (!ovSlots(k, 1) || !(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) { bgReg = -1; return; }
        UCopperListInit(u, OV_HT + 7 + 2 * n + 2 * k);
        ovHead(u);
        for (i = 0; i < n; i++) if (0x180 + 2 * (n + i) != bgReg) ovMove(u, 0x180 + 2 * (n + i), fg);
        for (r = 0; r < H; r += 2) {
            ovWait(u, ovTop + r);
            ovMove(u, (UWORD)bgReg, fg); ovSlot(u, r >> 1, 0);
        }
        ovTail(u);
        CEND(u);
        ovInstall(u);
        built = 1;
    }
    for (r = 0; r < H; r += 2) {
        /* row = 32 * r / H without a divide */
        for (acc += 64; acc >= H && row < 32; acc -= H) row++;
        ovPoke(r >> 1, 0, mix(fg, 0xf60, (WORD)((row * lv) >> 5)));
    }
    ovShow();
}

void meltRun(WORD (*wait)(WORD))
{
    struct Window *win = mcu->cu_Window;
    WORD f, c, n, o, end, lv = 0, wl = win->LeftEdge, wt = win->TopEdge, bg = mcu->cu_BgPen;
    /* the paper after the clear (BLACK may move it), probed: vtcon's unit keeps cu_BgPen at 0 whatever paper it draws,
       so with BLACK the glow went on pen 0's colour, under no pixel (AGA rig 33 2026-12-05) */
    if (rfProbe(mcu), rfPaper >= 0) bg = rfPaper;
    bgReg = bg < (1 << ovDepth) ? 0x180 + 2 * ((1 << ovDepth) + bg) : -1;
    ovResync();   /* soft overlay: the clear took the grabbed text too */
    for (c = 0; c < cols; c++) was[c] = 0;
    built = 0;
    end = mtEnd(dl, cols, H);
    fxSync();
    for (f = 1; f <= end; f = fxNext(f, 1, end)) {
        for (c = 0; c < cols; c++) {
            n = f - dl[c];
            if (n <= 0) continue;
            o = mtOff(n);
            if (o > H) o = H;
            if (o == was[c]) continue;
            if (o < H) BltBitMap(&sbm, X0 + c * XS, 0, &obm, X0 + c * XS, o, XS, H - o, 0xc0, 1, NULL);
            BltBitMap(&obm, X0 + c * XS, was[c], &obm, X0 + c * XS, was[c], XS, o - was[c], 0x00, 1, NULL);   /* the top it left */
            was[c] = o;
        }
        if (lv < 32) heat(lv = f < 32 ? f : 32);
        ovShow();   /* soft overlay: the frame's blits shown (hardware: the plane shows itself) */
        if (wait(1) || win->LeftEdge != wl || win->TopEdge != wt) break;
    }
    WaitBlit();
    BltClear(ovBuf, (ULONG)ovBpr * ovRows, 0); ovShow();   /* soft overlay: what is left of the text goes before ovStop */
    ovStop();
    FreeRaster(src, sw, H);
    src = NULL;
}
#endif
