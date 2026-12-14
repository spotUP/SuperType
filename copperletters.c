/* copperletters.c -- Copper Letters (COPPERLETTERS/S): raster bars that show only inside the typed letters.
 *
 * The text is typed as usual, so it stays real console text. A private extra bitplane (overlay.c) covers the
 * console band; its bits are set over the whole text area, once, at the start. With screen depth d a pixel of colour i
 * there shows colour 2^d + i, so the copper sets 2^d + i to colour i for every i except the text pen, and
 * rewrites 2^d + pen on every scanline: the bars show only where the letters are, the background stays.
 *
 * The list is built once. Each frame the per-line colour values are poked in place into the merged hardware list
 * (plan F19, probe P2: a rebuild per frame manages about 4 per second on a 68000). The slots are found after the
 * band's plane pointer move (0xe2 + 4 * depth, a register the screen itself never loads). A foreign RethinkDisplay
 * builds a new hardware list and reverts the pokes, so every value is also written to the user list's CopIns, and
 * a moved list or a slot that no longer holds the colour register is rescanned; a failed rescan skips the frame.
 *
 * The bars are the Up Rough demo system laser beams (laser.c laserOrRamp, its cb_fill_ramp_laser) OR'd together
 * as Model/Thamoz OR-bars.
 * Only V33 graphics calls (UCopperListInit, CWait/CMove/CBump, RethinkDisplay, GetRGB4, FreeCopList).
 * shortcut: 12-bit colours, also on AGA (as dotmatrix.c); add LOCT moves if a 24-bit palette looks wrong.
 * shortcut: RxOffset is ignored (as rowfall.c); a horizontally scrolled screen shows the bars shifted.
 * The text pen is measured from the screen bitmap (clPens), never taken from the unit: a vtcon Shell draws its own
 * text in its own pens (theme, ANSI) and its ROM unit keeps the ROM default pen 1, so the bars went to a colour no
 * pixel had (owner rig 32, Patina: list and slots right, nothing to see).
 * The plane never follows the cursor: a vtcon Shell hands out a ROM console unit whose cu_XCP and cu_YCP stay 0, 0
 * (as sprites.c found), and filling "the typed rows" from it set row 0 only, so every other row stayed plain.
 * Debug: when RAM:SuperType.copperletters exists (V36+), the window box, pen, register, band, whether the list is
 * attached and the first frame's band list (y, register, value, hardware slot) are written to it, as sprites.c.
 * Every run is appended under a "--- run" header (the first run in a window failed and the second overwrote its dump),
 * with the lists before and after install, rescans in the first frames, and why the hold ended (clNote).
 * The text pen is also measured before the Shell is cleared (supertype.c, rfProbe, as FALLINGROWS): measured after
 * the clear a blank window fell back to the unit's pen, which on vtcon is never the drawn pen (plain letters).
 */
#ifndef CL_HOST
#include <exec/exec.h>
#include <dos/dos.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include "vbcount.h"
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "overlay.h"
#include "rowfall.h"
#endif
#include "copperletters.h"
#include "laser.h"
#include "rasterbars.h"

#define BARS 3

/* a to b per 4-bit channel, t 0..32 */
UWORD clMix12(UWORD a, UWORD b, WORD t)
{
    UWORD r = 0; WORD s;
    for (s = 0; s < 12; s += 4) {
        WORD x = (a >> s) & 15, y = (b >> s) & 15;
        r |= (UWORD)((x + (((y - x) * t + 16) >> 5)) & 15) << s;   /* shift: -nostdlib has no __divs */
    }
    return r;
}

static UWORD ramps[BARS][LASER_OR_WORDS];
static WORD baked;

void clBars(WORD f, WORD rows, WORD *centre)
{
    WORD k;
    if (!baked) {   /* red, green, blue beams at full brightness, glow 18, as Up Rough copperbars.c */
        laserOrRamp(ramps[0], 15, 0, 0, 256, 256, 18, 256);
        laserOrRamp(ramps[1], 0, 15, 0, 256, 256, 18, 256);
        laserOrRamp(ramps[2], 0, 0, 15, 256, 256, 18, 256);
        baked = 1;
    }
    /* sine bounce over the whole band, first row to last, 1/3 turn apart (27/64 kept the bars off the top and
       bottom rows: owner rig 32, "it doesnt scroll over the entire height of the shell"). Phase 80/16384 turn a
       frame on the interpolated sine: the 64-step SIN7 at f*5>>4 moved only every ~3.2 frames, ~9 lines a jump
       (owner rig 33 AGA, "the bars move choppy"); the UWORD clock wraps on whole turns */
    for (k = 0; k < BARS; k++) {   /* rbSin -1024..1024 to 0..rows-1 */
        centre[k] = (WORD)(mulsw(rows - 1, rbSin((UWORD)((UWORD)f * 80 + k * 5376)) + 1024) >> 11);
        if (centre[k] > rows - 1) centre[k] = rows - 1;
    }
}

/* Model/Thamoz "OR-bars" (via Up Rough copperbars.h): the beams are OR'd together, so overlaps go white. Between
   beams a channel never drops below half the text colour, so the letters stay readable. */
UWORD clColour(WORD j, const WORD *centre, WORD fade, UWORD fg)
{
    UWORD c = 0, base = (UWORD)((fg >> 1) & 0x777), m, r = 0;
    WORD k, i;
    for (k = 0; k < BARS; k++) {
        i = j - centre[k] + LASER_OR_WORDS / 2;
        if (i >= 0 && i < LASER_OR_WORDS) c |= ramps[k][i];
    }
    for (m = 0xf00; m; m >>= 4) r |= (c & m) > (base & m) ? (c & m) : (base & m);
    return clMix12(r, fg, fade);
}

/* the value words of the first rows moves to reg after the first move to mark in a hardware list of max
   instructions (0xffff ends it); returns how many were found. Fewer than rows is still a result: the merged list
   may hold fewer band lines than the user list (a move dropped or clipped below the display), and refusing then
   left every line at the text pen's colour (owner rig 32 AGA, plain letters) */
WORD clScan(UWORD *w, WORD max, UWORD mark, UWORD reg, WORD rows, UWORD **slot)
{
    WORD i, k = 0, in = 0;
    for (i = 0; i < max && w[0] != 0xffff && k < rows; i++, w += 2)
        if (w[0] & 1) continue;   /* a WAIT or SKIP, not a move (1.3 lists hold waits whose first word looks like a register) */
        else if (!in) in = (w[0] & 0x1fe) == mark;
        else if ((w[0] & 0x1fe) == reg) slot[k++] = w + 1;
    return k;
}

/* set pixels x0..x1 on all rows of a band plane (bpr bytes a row), edge bytes masked */
void clFill(UBYTE *d, WORD bpr, WORD rows, WORD x0, WORD x1)
{
    WORD b0 = x0 >> 3, b1 = x1 >> 3, b;
    UBYTE m0 = (UBYTE)(0xff >> (x0 & 7)), m1 = (UBYTE)(0xff << (7 - (x1 & 7)));
    for (; rows > 0; rows--, d += bpr) {
        if (b0 == b1) { d[b0] |= m0 & m1; continue; }
        d[b0] |= m0; d[b1] |= m1;
        for (b = b0 + 1; b < b1; b++) d[b] = 0xff;
    }
}

/* the pens in byte columns b0..b1 of rows rows of a planar bitmap (plane p's row 0 at pl[p] + off, bpr bytes a row):
   count[pen] gets the pixels, *bg the most frequent pen (the paper), returned the most frequent other pen (the text)
   or -1 when the area is one colour. The ROM console's cursor is the paper complemented in every plane (15 on 4
   planes, 3 on 2): in a fresh Shell it was the only other pen, so effects coloured the cursor and no text. That pen
   covering at most cell pixels (one character cell) is the cursor, not text: the next pen is taken, or -1.
   count[] adds up over calls (the caller zeroes it), so the visible parts of a window are counted one by one and a
   last call with rows 0 picks from the sum (W212: a window in front, the DOpus button bank, was counted too) */
static const UBYTE nib[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};   /* set bits per nibble (clPens) */
WORD clPens(UBYTE **pl, WORD depth, WORD bpr, LONG off, WORD rows, WORD b0, WORD b1, LONG *count, WORD *bg, LONG cell)
{
    WORD n = 1 << depth, p, b, k, pen = -1, cur;
    UBYTE *r[8];
    for (; rows > 0; rows--, off += bpr) {
        for (p = 0; p < depth; p++) r[p] = pl[p] + off;
        for (b = b0; b <= b1; b++) {
            UBYTE v[8], mixed = 0; WORD c = 0, mp = 0;
            /* four bytes of one pen at once (an even address is all a 68000 long read needs: planes and bpr are even):
               byte by byte, the scan of a 640 wide window took the A500 about 3 s (W117) */
            if (!(b & 1) && b + 3 <= b1) {
                for (p = 0; p < depth; p++) {
                    ULONG w = *(ULONG *)(r[p] + b);
                    if (w == 0xffffffffUL) c |= 1 << p; else if (w) break;
                }
                if (p == depth) { count[c] += 32; b += 3; continue; }
                c = 0;
            }
            for (p = 0; p < depth; p++) {
                v[p] = r[p][b];
                if (v[p] == 0xff) c |= 1 << p; else if (v[p]) { mixed++; mp = p; }
            }
            if (!mixed) { count[c] += 8; continue; }   /* a byte of one pen: most of a text window */
            if (mixed == 1) {   /* one plane splits the byte between two pens (text on its paper): no pixel loop */
                k = nib[v[mp] >> 4] + nib[v[mp] & 15];
                count[c | 1 << mp] += k; count[c] += 8 - k; continue;
            }
            for (k = 0; k < 8; k++) {
                for (c = 0, p = 0; p < depth; p++) if (v[p] & (0x80 >> k)) c |= 1 << p;
                count[c]++;
            }
        }
    }
    for (*bg = 0, p = 1; p < n; p++) if (count[p] > count[*bg]) *bg = p;
    cur = (WORD)((n - 1) ^ *bg);
    if (count[cur] > cell) cur = -1;
    for (p = 0; p < n; p++) if (p != *bg && p != cur && count[p] && (pen < 0 || count[p] > count[pen])) pen = p;
    return pen;
}

/* one area measured on its own (rowfall.c rfProbe): a fresh count, as clPens adds to the caller's since W212.
   rfProbe's count was left uninitialised, the paper came out of stack garbage (pen 0 on the AGA vtcon rig, not 8),
   so PICTURE recoloured COLOR00 and not the paper its value-0 pixels are drawn in (W217) */
WORD clMeasure(UBYTE **pl, WORD depth, WORD bpr, LONG off, WORD rows, WORD b0, WORD b1, LONG cell, WORD *bg)
{
    LONG count[256];   /* 8 planes (W237) */
    WORD i;
    for (i = 0; i < 256; i++) count[i] = 0;
    return clPens(pl, depth, bpr, off, rows, b0, b1, count, bg, cell);
}

/* one character cell's two pens from its count by pen (supertype.c rbLatePen): the paper has the most pixels, the
   glyph the rest. -1 unless exactly two pens are used (a blank cell, or a cell caught half drawn) */
WORD clTwo(const LONG *count, WORD n, WORD *bg)
{
    WORD p, a = -1, b = -1;
    for (p = 0; p < n; p++)
        if (count[p]) { if (a < 0) a = p; else if (b < 0) b = p; else return -1; }
    if (b < 0) return -1;
    if (count[a] < count[b]) { p = a; a = b; b = p; }
    *bg = a;
    return b;
}

#ifndef CL_HOST
#define MAXL 512
extern struct GfxBase *GfxBase;

static struct ConUnit *cu;
static struct Window *win;
/* per band line, one block AllocMem'd in clStart and freed in clStop (not BSS: 4 KB taken by every SuperType run) */
static struct CopIns **ins;   /* the per-line colour moves in the user list */
static UWORD **slot;          /* their value words in the merged hardware list */
static UWORD *hw, reg, fg;         /* hw: the hardware list the slots point into; reg: 0x180 + 2 * (2^d + pen) */
static WORD on, rows, frame, ns;   /* ns: slots found by scan */

/* find the slots after the band's plane pointer move; 0 = no hardware list or no mark */
static WORD scan(void)
{
    struct cprlist *h = GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
    hw = NULL; ns = 0;
    if (!h || !(ns = clScan(h->start, h->MaxCount, (UWORD)(0xe2 + 4 * ovDepth), reg, rows, slot))) return 0;
    hw = h->start;
    return 1;
}

static BPTR dbg;   /* RAM:SuperType.copperletters when it exists (V36+) */
static WORD dumped;   /* the first frame's band list is written */

static void note(const char *f, LONG a, LONG b, LONG c, LONG d, LONG e)
{
    LONG v[5];
    if (!dbg) return;
    v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e;
    VFPrintf(dbg, (STRPTR)f, v);
}

void clNote(const char *f, LONG a, LONG b) { note(f, a, b, 0, 0, 0); }

static WORD no(const char *why) { note("refused: %s\n", (LONG)why, 0, 0, 0, 0); if (dbg) { Close(dbg); dbg = 0; } return 0; }

WORD clStart(struct ConUnit *c)
{
    struct Screen *scr;
    struct ViewPort *vp;
    struct UCopList *u;
    struct BitMap *bm;
    LONG count[16];
    WORD top, bot, i, n, pen, bgp, ry, ys, x0, x1;
    struct ClipRect *cr;
    cu = c; win = cu->cu_Window; scr = win->WScreen; vp = &scr->ViewPort; bm = scr->RastPort.BitMap;
    if (on) return 0;
    if (DOSBase->dl_lib.lib_Version >= 36 && (dbg = Open("RAM:SuperType.copperletters", MODE_OLDFILE))) Seek(dbg, 0, OFFSET_END);
    dumped = 0;
    note("--- run at frame %ld: UCopIns %lx DspIns %lx hardware list %lx\n", VBNOW(), (LONG)vp->UCopIns, (LONG)vp->DspIns,
         GfxBase->ActiView ? (LONG)GfxBase->ActiView->LOFCprList : 0, 0);
    note("win %ld,%ld %ldx%ld depth %ld\n", win->LeftEdge, win->TopEdge, win->Width, win->Height, scr->RastPort.BitMap->Depth);
    note("unit cursor %ld,%ld max %ld,%ld pen %ld\n", cu->cu_XCP, cu->cu_YCP, cu->cu_XMax, cu->cu_YMax, cu->cu_FgPen);
    note("unit origin %ld,%ld cell %ldx%ld bg pen %ld\n", cu->cu_XROrigin, cu->cu_YROrigin, cu->cu_XRSize, cu->cu_YRSize, cu->cu_BgPen);
    /* GetBitMapAttr is V39: a 1.3 machine has only planar screens */
    if (GfxBase->LibNode.lib_Version >= 39 && !(GetBitMapAttr(scr->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD)) return no("not a planar screen");
    ys = cu->cu_YRSize; ry = vp->RasInfo->RyOffset;
    top = win->TopEdge + cu->cu_YROrigin - ry;
    /* the unit's rows can run past the window's inner box (vtcon unit 26 rows, box 198 lines on rig 32) */
    bot = top + (cu->cu_YMax + 1) * ys - 1;
    if (bot > win->TopEdge + win->Height - win->BorderBottom - 1 - ry) bot = win->TopEdge + win->Height - win->BorderBottom - 1 - ry;
    if (!ovStart(vp, scr->RastPort.BitMap, top, bot)) return no("no band plane (interlace, no fetch slot, depth, memory)");
    n = 1 << ovDepth; rows = ovRows;
    x0 = win->LeftEdge + cu->cu_XROrigin; x1 = x0 + (cu->cu_XMax + 1) * cu->cu_XRSize - 1;
    if (x1 >= ovBpr * 8) x1 = ovBpr * 8 - 1;
    /* shortcut: one pen, the most used one that is not the paper; text in other pens (ANSI colours) stays plain,
       give each used pen its own per-line move if that is wanted (about 8 lores pixels of beam time a move) */
    /* only the window's visible parts (its layer's ClipRects that are not obscured) are measured and get the band
       plane: the whole box also counted a window in front (the DOpus button bank, pen 3 fill), took its pen as the
       text pen and set the plane over it, so the bars showed in the bank and not in the Shell (W212, rig 33 AGA) */
    for (i = 0; i < n; i++) count[i] = 0;
    LockLayerRom(win->WLayer);
    for (cr = win->WLayer->ClipRect; cr; cr = cr->Next) {
        WORD a = cr->bounds.MinX > x0 ? cr->bounds.MinX : x0, b = cr->bounds.MaxX < x1 ? cr->bounds.MaxX : x1;
        WORD r0 = cr->bounds.MinY > top + ry ? cr->bounds.MinY - (top + ry) : 0;
        WORD r1 = cr->bounds.MaxY < top + ry + rows - 1 ? cr->bounds.MaxY - (top + ry) : rows - 1;
        if (cr->obscured || a > b || r0 > r1) continue;
        clPens(bm->Planes, ovDepth, ovBpr, (LONG)(top + ry + r0) * ovBpr, r1 - r0 + 1, (a + 7) >> 3, (b - 7) >> 3, count, &bgp, 0);
        clFill(ovBuf + (LONG)r0 * ovBpr, ovBpr, r1 - r0 + 1, a, b);
        note("visible x %ld..%ld band rows %ld..%ld\n", a, b, r0, r1, 0);
    }
    UnlockLayerRom(win->WLayer);
    pen = clPens(bm->Planes, ovDepth, ovBpr, 0, 0, 0, -1, count, &bgp, (LONG)cu->cu_XRSize * cu->cu_YRSize);   /* rows 0: the pick */
    for (i = 0; i < n; i++) if (count[i]) note("pen %ld pixels %ld colour %lx\n", i, count[i], GetRGB4(vp->ColorMap, i), 0, 0);
    note("paper pen %ld text pen %ld (-1: blank window, the pen measured before the clear %ld is used)\n", bgp, pen, rfProbe(cu), 0, 0);
    if (pen < 0) pen = rfProbe(cu);   /* the window was cleared before clStart: the pen of the text it had */
    if (pen < 0) pen = cu->cu_FgPen;
    if (pen == bgp || pen < 0 || pen >= n || rows > MAXL || !(ins = AllocMem((LONG)rows * 8, MEMF_PUBLIC))
        || !(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) {
        if (ins) { FreeMem(ins, (LONG)rows * 8); ins = NULL; }
        ovStop(); return no("pen, band height or memory");
    }
    slot = (UWORD **)(ins + rows);
    reg = (UWORD)(0x180 + 2 * (n + pen));
    fg = (UWORD)GetRGB4(vp->ColorMap, pen);
    UCopperListInit(u, OV_HT + 9 + 2 * n + 2 * rows);
    /* the band's other colours load two lines above it: after ovHead's wait the plane is on at once, and the up to 15
       moves before the first row's colour ran into the visible start of the band's first line, which then showed the
       overlay colours as they were outside the band (unverified cause of the line at the top, owner rig 32 AGA).
       shortcut: at depth 4 the pointer shows those colours on the two lines above the band (the sprite bank switch
       starts at the band), move the loads into the previous line's blank if that is seen */
    if (ovTop >= 2) ovWait(u, ovTop - 2);
    for (i = 0; i < n; i++) if (i != pen) ovMove(u, 0x180 + 2 * (n + i), (UWORD)GetRGB4(vp->ColorMap, i));
    ovHead(u);
    for (i = 0; i < rows; i++) {
        if (i) ovWait(u, ovTop + i);
        ovMove(u, reg, fg);
        ins[i] = u->CopList->CopPtr - 1;
    }
    ovTail(u);
    CEND(u);
    ovInstall(u);
    note("after install: UCopIns %lx hardware list %lx start %lx\n", (LONG)vp->UCopIns, GfxBase->ActiView ? (LONG)GfxBase->ActiView->LOFCprList : 0,
         GfxBase->ActiView && GfxBase->ActiView->LOFCprList ? (LONG)GfxBase->ActiView->LOFCprList->start : 0, 0, 0);
    note("band y %ld rows %ld x %ld..%ld bytes a row %ld\n", ovTop, rows, x0, x1, ovBpr);
    note("register %lx text colour %lx list attached %ld modes %lx\n", reg, fg, vp->UCopIns == u, vp->Modes, 0);
    note("band plane %lx fetch offset %ld first bytes %lx %lx\n", (LONG)ovBuf, ovOffx, *(ULONG *)ovBuf, *(ULONG *)(ovBuf + 4), 0);
    frame = 0; hw = NULL; on = 1;
    return 1;
}

void clFrame(WORD fade, WORD d)
{
    struct cprlist *h = GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
    WORD centre[BARS], j;
    UWORD v;
    if (!on) return;
    if (!h || h->start != hw || !ns || (slot[0][-1] & 0x1fe) != reg) {   /* new hardware list: find the slots */
        scan();
        if (frame < 20) note("frame %ld scan: hardware list %lx slots %ld\n", frame, (LONG)hw, ns, 0, 0);
    }
    clBars(frame, rows, centre);
    frame += d;   /* real frames: a slow frame steps ahead, never slows the bars */
    for (j = 0; j < rows; j++) {
        v = clColour(j, centre, fade, fg);
        ins[j]->DESTDATA = (WORD)v;
        if (j < ns && hw && (slot[j][-1] & 0x1fe) != reg) scan();   /* the list moved under us */
        if (j < ns && hw) *slot[j] = v;
    }
    if (dbg && !dumped) {   /* the first frame: what was built and where it went in the hardware list */
        note("hardware list %lx slots %ld of %ld\n", (LONG)hw, ns, rows, 0, 0);
        if (h) {   /* what the hardware list loads: plane count (0x100), colour bank (0x106), fetch (0x1fc), band plane pointer */
            UWORD *w = h->start, e = (UWORD)(0xe0 + 4 * ovDepth);
            for (j = 0; j < h->MaxCount && w[0] != 0xffff; j++, w += 2)
                if ((w[0] & 0x1fe) == 0x100 || (w[0] & 0x1fe) == 0x106 || (w[0] & 0x1fe) == 0x1fc || (w[0] & 0x1fc) == e)
                    note("list %ld: %lx = %lx\n", j, w[0] & 0x1fe, w[1], 0, 0);
        }
        for (j = 0; j < rows; j++)
            note("y %ld reg %lx value %lx slot %lx\n", ovTop + j, reg, (UWORD)ins[j]->DESTDATA, j < ns && hw ? *slot[j] : -1, 0);
        dumped = 1;   /* the file stays open for the rescans and the hold's end, closed in clStop */
    }
    /* lines with no slot in the hardware list: merge the user list again, as Raster Bars does every frame */
    if (ns < rows) RethinkDisplay();
}

void clStop(void)
{
    if (!on) return;
    on = 0;
    note("stop after %ld frames\n", frame, 0, 0, 0, 0);
    if (dbg) { Close(dbg); dbg = 0; }
    ovStop();
    FreeMem(ins, (LONG)rows * 8); ins = NULL;
}
#endif
