/* barrel.c -- Barrel Roll (BARRELROLL/S, plan section 2.1, browser draft supertype-drafts/effects.js
 * barrelIn). CARRY text model: the console prints nothing while the page unrolls; the glyphs are drawn once into the
 * overlay plane (overlay.c) on their own lines, and every frame a new copper list points the plane, line by line, at
 * the page row that line shows. A cylinder of radius 14 lines rolls down the page in 150 frames: above it the page
 * shows as it is, on it the rows are squeezed toward its edges (arcsine) and shaded toward the background, below it
 * the lines are blank. On the last frame the console prints the page and the overlay goes off.
 *
 * Band rows: row 0 is the window's text top, the page is rows y0..yEnd-1, row yEnd stays zero and is where blank
 * lines point. Layout comes from dotmatrix.c; this file only draws.
 * shortcut: only overlay colour 2^depth + lp (overlay over the paper pen; vtcon's paper is not pen 0) is shaded per
 *   line; overlay pixels over old text above the page (the top of the cylinder) keep the plain text colour, upgrade if
 *   that shows.
 * shortcut: glyphs in the console font's plain style, escape sequences show when the page lands (as rowfall.c).
 */
#ifndef BR_HOST
#include <exec/types.h>
#include <exec/exec.h>
#include <exec/memory.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include "overlay.h"
#include "vbcount.h"
#include "copperletters.h"
#endif
#include "barrel.h"

/* d = y - edge, -14..14: OFF = src - y = round(-R - d + R * (asin(d / R) + pi / 2)), L = round(32 * 0.85 * (d / R)^2) */
static const UBYTE OFF[2 * BR_R + 1] = { 0, 4, 6, 6, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 9, 9, 9,
    10, 10, 12, 16 };
static const UBYTE L[2 * BR_R + 1] = { 27, 23, 20, 17, 14, 11, 9, 7, 5, 3, 2, 1, 1, 0, 0, 0, 1, 1, 2, 3, 5, 7, 9, 11,
    14, 17, 20, 23, 27 };

/* draft: edge = y0 - R + (yEnd - y0 + 2.6 R) * f / 150, as ((yEnd - y0) * 5 + 13 R) * f / 750 floored; the divide
   is 11 steps of shift and subtract (-nostdlib has no __divs); needs yEnd - y0 <= 1024 */
WORD brEdge(WORD y0, WORD yEnd, WORD f)
{
    LONG p = (LONG)(WORD)((yEnd - y0) * 5 + 13 * BR_R) * (WORD)f, d = 750L << 10;
    WORD q = 0, b;
    for (b = 1024; b; b >>= 1, d >>= 1) if (p >= d) { p -= d; q |= b; }
    return (WORD)(y0 - BR_R + q);
}

WORD brSrc(WORD y, WORD y0, WORD yEnd, WORD edge, WORD *l)
{
    WORD d = y - edge, s = y;
    *l = -1;
    if (d > BR_R) return -1;   /* not unrolled yet */
    if (d >= -BR_R) { s = y + OFF[d + BR_R]; *l = L[d + BR_R]; }
    return s < y0 || s >= yEnd ? -1 : s;
}

#ifndef BR_HOST
void brRun(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg, UWORD bg,
           WORD lp, WORD (*wait)(WORD), void (*land)(void))
{
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    struct BitMap obm;
    struct RastPort rp;
    struct UCopList *u;
    WORD xs = cu->cu_XRSize, ys = cu->cu_YRSize, x0 = win->LeftEdge + cu->cu_XROrigin;
    WORD T = win->TopEdge + cu->cu_YROrigin - scr->ViewPort.RasInfo->RyOffset, y0 = r0 * ys, yEnd = y0 + R * ys;
    WORD wl = win->LeftEdge, wt = win->TopEdge, sw = scr->Width, rs = y0 > BR_R ? y0 - BR_R : 0;
    WORD i, n, f, y, s, l, edge;
    UWORD hi = clMix12(fg, 0xfff, 8), cur;   /* crest: a quarter toward white, half read as white rows */
    UBYTE ch;

    if (yEnd - y0 > 1024 || !ovStartRows(&scr->ViewPort, scr->RastPort.BitMap, T, T + yEnd, OV_SOFT)) { land(); return; }
    n = 1 << ovDepth;
    if (lp < 0 || lp >= n) lp = 0;
    InitBitMap(&obm, 1, (WORD)(ovBpr << 3), (WORD)(yEnd + 1));
    obm.BytesPerRow = ovBpr; obm.Planes[0] = ovBuf;   /* byte b of an overlay row is screen byte column b */
    InitRastPort(&rp); rp.BitMap = &obm;
    SetFont(&rp, cu->cu_Font); SetAPen(&rp, 1); SetDrMd(&rp, JAM1);
    for (i = 0; i < len; i++) {
        WORD x;
        if (pos[i] == 0xffff) continue;
        x = x0 + (pos[i] & 0xff) * xs;
        if (x < 0 || x + xs > sw) continue;
        ch = page[i];
        Move(&rp, x, y0 + (pos[i] >> 8) * ys + rp.TxBaseline);
        Text(&rp, (STRPTR)&ch, 1);
    }
    WaitBlit();
    /* one list, poked in place each frame (W245): per line from rs a plane pointer pair and colour n + lp, every line */
    if (!ovSlots((WORD)(yEnd - rs + 1), 3) || !(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) {
        land(); ovStop(); return;
    }
    UCopperListInit(u, (WORD)(OV_HT + 7 + 2 * n + 4 * (yEnd - rs + 1)));
    ovHead(u);
    for (i = 0; i < n; i++) ovMove(u, 0x180 + 2 * (n + i), fg);
    for (y = rs; y <= yEnd; y++) {   /* rows above rs show themselves: the plane runs on from row 0 */
        ULONG p = (ULONG)ovBuf + ovOffx + (LONG)yEnd * ovBpr;
        if (y) ovWait(u, ovTop + y);
        ovMove(u, 0xe0 + 4 * ovDepth, (UWORD)(p >> 16)); ovSlot(u, y - rs, 0);   /* at line start, before the fetch */
        ovMove(u, 0xe2 + 4 * ovDepth, (UWORD)p); ovSlot(u, y - rs, 1);
        ovMove(u, 0x180 + 2 * (n + lp), fg); ovSlot(u, y - rs, 2);
    }
    ovTail(u);
    CEND(u);
    ovInstall(u);
    fxSync();
    for (f = 0; f <= BR_END; f = fxNext(f, 1, BR_END)) {
        edge = brEdge(y0, yEnd, f);
        cur = fg;
        for (y = rs; y <= yEnd; y++) {
            ULONG p;
            s = y < yEnd ? brSrc(y, y0, yEnd, edge, &l) : -1;
            p = (ULONG)ovBuf + ovOffx + (LONG)(s < 0 ? yEnd : s) * ovBpr;
            if (s >= 0) cur = l < 0 ? fg : clMix12(hi, bg, l);
            ovPoke(y - rs, 0, (UWORD)(p >> 16)); ovPoke(y - rs, 1, (UWORD)p); ovPoke(y - rs, 2, cur);
        }
        ovShow();
        if (wait(1) || win->LeftEdge != wl || win->TopEdge != wt) break;
    }
    land();   /* the real text, where the drawn one is */
    WaitTOF(); WaitTOF();
    ovStop();
}
#endif
