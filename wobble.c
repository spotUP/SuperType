/* wobble.c -- Sine Wobble (WOBBLE, plan section 2.1, browser draft supertype-drafts/effects.js
 * wobbleIn). CARRY text model: the page is drawn once, then blitted into pre-shifted copies (plan F10: BPLCON1 is
 * shared by every plane of the line, so it cannot stay inside the window, F11). Each copy holds the page shifted
 * sideways by a multiple of the step and clipped to the window's text columns, so no copy draws outside the
 * Shell's inner box. On every band line the copper loads the overlay plane pointer with one row of one copy (the
 * sideways shift picks the copy, a small row offset bends the lines) and sets the overlay colour. The list is built
 * once; each frame its pointer and colour words are poked in place in the hardware list (as copperletters.c does).
 * Lines below the reveal point at a blank row. The wobble eases out to zero by frame WB_RUN; on the last frame the
 * console prints the page and the overlay goes off, so the real text replaces the drawn one in the same place.
 *
 * Layout comes from dotmatrix.c (the page buffer, its cell positions and the room-making), as for rowfall.c.
 * shortcut: glyphs are drawn in the console font's plain style; escape sequences show only when the page lands.
 * shortcut: the copies cost (17, 9 or 5) * page lines * screen bytes per row of chip memory; with too little chip
 *   (64 KB must stay free) the page just prints. Upgrade to blitting one shifted row per line if that bites.
 */
#ifndef WB_HOST
#include <exec/types.h>
#include <exec/exec.h>
#include <exec/memory.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <graphics/copper.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <hardware/custom.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include "overlay.h"
#include "vbcount.h"
#endif
#include "copperletters.h"
#include "wobble.h"
#include "rasterbars.h"

/* a in 1/256: 1 - f / WB_RUN, 0 after; no divide (-nostdlib has no __divs) */
static WORD a256(WORD f) { return f >= WB_RUN ? 0 : (WORD)(mulsw(WB_RUN - f, 328) >> 8); }

/* draft amp = 30 * a^2 (here WB_MAXS * a^2), in 1/256 pixel */
static LONG ampQ(WORD f) { WORD a = a256(f); return (mulsw(a, a) * WB_MAXS) >> 8; }

/* phases in 1/256 of a turn per line and per frame: the draft's 0.085 and 0.16 radians (shift), 0.21 and 0.13 (row) */
WORD wbShift(WORD y, WORD f)
{
    return (WORD)(mulsw(ampQ(f), SIN7(((mulsw(y, 222) + mulsw(f, 417)) >> 8) & 63)) >> 15);
}

WORD wbRow(WORD y, WORD f)
{
    return (WORD)(mulsw(ampQ(f), SIN7(((mulsw(y, 548) + mulsw(f, 339)) >> 8) & 63)) >> 18);
}

UWORD wbColour(WORD y, WORD f, UWORD fg)
{
    WORD p = ((y * 2 + f * 3) >> 2) & 63;
    UWORD h = (UWORD)(((8 + ((SIN7(p) * 7) >> 7)) << 8) | ((8 + ((SIN7((p + 21) & 63) * 7) >> 7)) << 4)
                      | (8 + ((SIN7((p + 43) & 63) * 7) >> 7)));
    return clMix12(h, fg, 32 - (a256(f) >> 3));
}

#ifndef WB_HOST
#define MAXL 512
extern struct GfxBase *GfxBase;

/* per band line: the PTH, PTL and colour moves in the user list and their value words in the merged hardware list;
   AllocMem'd per run (not BSS: 12 KB taken by every SuperType run) */
struct WbLine { struct CopIns *ins[3]; UWORD *slot[3]; };
static struct WbLine *ln;
static UWORD *hw;

/* find the slots after the band's first plane pointer move (ovHead's) */
static WORD scan(WORD rows, UWORD pth, UWORD creg)
{
    struct cprlist *h = GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
    UWORD *w, r;
    WORD i, k = 0, in = 0;
    hw = NULL;
    if (!h) return 0;
    for (i = 0, w = h->start; i < h->MaxCount && w[0] != 0xffff && k < rows; i++, w += 2) {
        if (w[0] & 1) continue;   /* a WAIT or SKIP, not a move */
        r = w[0] & 0x1fe;
        if (!in) in = r == pth + 2;
        else if (r == pth) ln[k].slot[0] = w + 1;
        else if (r == pth + 2) ln[k].slot[1] = w + 1;
        else if (r == creg) ln[k++].slot[2] = w + 1;
    }
    if (k < rows) return 0;
    hw = h->start;
    return 1;
}

static void poke(WORD i, WORD j, UWORD v)
{
    if (hw) *ln[i].slot[j] = v;
    ln[i].ins[j]->DESTDATA = (WORD)v;
}

void wbRun(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg,
           WORD (*wait)(WORD), void (*land)(void))
{
    static const UBYTE lg[3] = { 1, 2, 3 };
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    struct ViewPort *vp = &scr->ViewPort;
    struct BitMap sbm, cbm;
    struct RastPort rp;
    struct UCopList *u = NULL;
    PLANEPTR pl;
    UBYTE *cp = NULL, ch;
    WORD xs = cu->cu_XRSize, ys = cu->cu_YRSize, x0 = win->LeftEdge + cu->cu_XROrigin, x1;
    WORD top = win->TopEdge + cu->cu_YROrigin - vp->RasInfo->RyOffset + r0 * ys;
    WORD H = R * ys, sw = (scr->Width + 15) & ~15, wl = win->LeftEdge, wt = win->TopEdge;
    WORD i, c, s, f, n, rowsC = H + 2 * WB_PAD, S = 0, step = 0, nc = 0, k;
    LONG csz = 0;
    UWORD pth, creg;

    x1 = x0 + (cu->cu_XMax + 1) * xs - 1;
    if (x1 >= sw) x1 = sw - 1;
    /* GetBitMapAttr is V39: a 1.3 machine has only planar screens */
    if (H > MAXL || x1 < x0 || (GfxBase->LibNode.lib_Version >= 39
                                && !(GetBitMapAttr(scr->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD))) { land(); return; }
    if (!(pl = AllocRaster(sw, H))) { land(); return; }
    InitBitMap(&sbm, 1, sw, H); sbm.Planes[0] = pl;
    BltClear(pl, RASSIZE(sw, H), 0);
    InitRastPort(&rp); rp.BitMap = &sbm;
    SetFont(&rp, cu->cu_Font); SetAPen(&rp, 1); SetDrMd(&rp, JAM1);
    for (i = 0; i < len; i++) {
        WORD x;
        if (pos[i] == 0xffff) continue;
        x = x0 + (pos[i] & 0xff) * xs;
        if (x < 0 || x + xs > sw) continue;
        ch = page[i];
        Move(&rp, x, (pos[i] >> 8) * ys + rp.TxBaseline);
        Text(&rp, (STRPTR)&ch, 1);
    }
    if (!ovStart(vp, scr->RastPort.BitMap, top, top + H - 1)) { FreeRaster(pl, sw, H); land(); return; }
    n = 1 << ovDepth;
    pth = (UWORD)(0xe0 + 4 * ovDepth); creg = (UWORD)(0x180 + 2 * n);
    /* a copy row: the fetch starts ovOffx bytes into it and reads at most the screen width plus a scroll word */
    S = (WORD)(ovOffx + (sw >> 3) + 2);
    for (k = 0; k < 3 && !cp; k++) {   /* pixel steps 2, 4, 8: 17, 9 or 5 copies */
        step = 1 << lg[k]; nc = (2 * WB_MAXS >> lg[k]) + 1;
        csz = (LONG)S * rowsC;
        if (AvailMem(MEMF_CHIP) >= csz * nc + 65536) cp = AllocMem(csz * nc, MEMF_CHIP | MEMF_CLEAR);
    }
    if (!cp || !(ln = AllocMem((LONG)H * sizeof(*ln), MEMF_PUBLIC))
        || !(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) goto out;
    for (c = 0; c < nc; c++) {   /* copy c: the page shifted c * step - WB_MAXS pixels, cut at the text columns */
        WORD w = x1 - x0 + 1;
        s = c * step - WB_MAXS;
        if (w - (s < 0 ? -s : s) <= 0) continue;
        InitBitMap(&cbm, 1, S * 8, rowsC); cbm.Planes[0] = cp + csz * c;
        if (s >= 0) BltBitMap(&sbm, x0, 0, &cbm, x0 + s, WB_PAD, w - s, H, 0xc0, 1, NULL);
        else BltBitMap(&sbm, x0 - s, 0, &cbm, x0, WB_PAD, w + s, H, 0xc0, 1, NULL);
    }
    WaitBlit();
    UCopperListInit(u, OV_HT + 10 + 2 * n + 4 * H);
    ovHead(u);
    for (i = 1; i < n; i++) ovMove(u, (UWORD)(creg + 2 * i), fg);
    for (i = 0; i < H; i++) {   /* every line starts on the blank row 0 of copy 0 */
        ULONG p = (ULONG)cp + ovOffx;
        if (i) ovWait(u, ovTop + i);
        ovMove(u, pth, (UWORD)(p >> 16)); ln[i].ins[0] = u->CopList->CopPtr - 1;
        ovMove(u, (UWORD)(pth + 2), (UWORD)p); ln[i].ins[1] = u->CopList->CopPtr - 1;
        ovMove(u, creg, wbColour(i, 0, fg)); ln[i].ins[2] = u->CopList->CopPtr - 1;
    }
    ovTail(u);
    CEND(u);
    ovInstall(u); u = NULL;
    hw = NULL;
    fxSync();
    for (f = 1; f <= WB_FRAMES; f = fxNext(f, 1, WB_FRAMES)) {
        struct cprlist *h = GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
        WORD vis = (f * 5) >> 1;
        if (!h || h->start != hw || (ln[0].slot[0][-1] & 0x1fe) != pth) scan(H, pth, creg);   /* none found: the user list only */
        for (i = 0; i < H; i++) {
            ULONG p = (ULONG)cp + ovOffx;
            if (i <= vis) {
                c = (wbShift(i, f) + WB_MAXS + (step >> 1)) >> lg[k - 1];
                if (c >= nc) c = nc - 1;
                p += csz * c + (LONG)S * (WB_PAD + i + wbRow(i, f));
            }
            poke(i, 0, (UWORD)(p >> 16)); poke(i, 1, (UWORD)p); poke(i, 2, wbColour(i, f, fg));
        }
        if (wait(1) || win->LeftEdge != wl || win->TopEdge != wt) break;
    }
out:
    land();   /* the real text, where the drawn one is */
    WaitTOF(); WaitTOF();
    ovStop();
    if (u) FreeMem(u, sizeof(*u));
    if (cp) FreeMem(cp, csz * nc);
    if (ln) { FreeMem(ln, (LONG)H * sizeof(*ln)); ln = NULL; }
    FreeRaster(pl, sw, H);
}
#endif
