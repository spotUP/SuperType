/* overlay.c -- the overlay engine (plan F7, F17, section 5.2 "overlay"): one extra bitplane switched on by a user
 * copper list on the lines top..bot of the screen, from probe P1 (probes/p1.c install(), common_fn.h sysreg and
 * hwbplcon0). The plane sits above the screen's own planes, so with screen depth d its pixels show colours 2^d to
 * 2^(d+1)-1, which no window uses; ovColour sets them all to one colour, so a set overlay pixel shows that colour
 * over background and text alike. The colours are put back after the band.
 *
 * ovLines gives colour 2^d one value per overlay row and the colours above it the screen's own pens (Raster Bars).
 * Only V33 (Kickstart 1.3) calls: UCopperListInit, CWAIT/CMOVE, FreeCopList, RethinkDisplay, GetRGB4.
 * (AGA only, so V39: GetRGB32 for the sprite colours the band moves to bank 32..47.)
 * shortcut: one screen in the view assumed (hwbplcon0 takes the first BPLCON0 with planes); fine for a Workbench
 *   shell window, add a per-viewport search if a dragged-down screen shows a wrong plane count.
 * Colours: ovColour24 is 8 bits a gun on AGA (LOCT second write, BPLCON3 bit 9), 12 bits on OCS/ECS.
 * ovLines on AGA: a band colour equal to a screen pen's (or the paper's) 12 bits shows that pen's exact 24 bits.
 * shortcut: no interlace unless every band row is alike (ovStartRows same: one plane pointer for both fields), depth 1..4 (overlay colours stay in the 32 OCS registers,
 *   no AGA bank switch) and only where the fetch has a slot for one more plane (ovFits); other screens get no overlay.
 * shortcut: windows in front of the band show the overlay too (plan R12: the effect is short).
 */
#include <exec/exec.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#define OVGEO_HW
#include "overlay.h"
#include "ovrun.h"

UBYTE *ovBuf;
WORD ovBpr, ovTop, ovRows, ovDepth;
LONG ovOffx;

static struct ViewPort *vp;
static struct UCopList *list, *prevIns;
static LONG size, offx, pad;
static WORD depth, bot, have, aga;
static WORD lace;   /* 1 = interlace: copper waits count field lines, two band rows each */
static UWORD bc0, bc3, bc4, back[16];
static ULONG rgbNow, spr24[16], pen24[16], back24[16];   /* pen24: the screen pens 0..n-1, back24: colours n..2n-1 (AGA) */
static UBYTE *alt;   /* ovDouble: the other plane (ovBuf is the hidden one) */
/* the installed one-colour band's pointer and colour moves: in the user list (runIns, NULL: another kind of list),
   their words, and where they stand in the hardware list at hwAt (runHw, NULL: not looked up) */
static struct CopIns *runIns;
static UWORD run[2 * OV_RUN], *runHw, *hwAt;
static WORD runN;
static WORD spr;   /* 1 = the sprites moved to colours 32..47 in the band (AGA, depth 4, sprite bank 16) */

WORD ovStartRows(struct ViewPort *v, struct BitMap *bm, WORD t, WORD b, WORD same)
{
    LONG bc;
    WORD i, n;
    if (ovBuf) return 0;
    vp = v; depth = bm->Depth;
    /* interlace: whole field lines (a copper wait cannot split a pair), so each field reads rows 0, 2, .. of the band
       shortcut: an odd top starts the band a row early and an even bottom ends it a row early, the rows
       dotmatrix.c beam()'s waits cover; per-field lists if a caller needs the exact rows */
    lace = (vp->Modes & LACE) ? 1 : 0;
    if (lace) { t &= ~1; b = (b - 1) | 1; }
    bot = b;
    if (((vp->Modes & LACE) && !same) || !ovFits(depth, vp->Modes, ovgHwfmode()) || b < t) return 0;
    if ((bc = ovgHwbplcon0()) < 0 || ((bc >> 12) & 7) != depth || (bc & 0x0010)) return 0;   /* 0x10: BPU3, 8 planes */
    ovBpr = bm->BytesPerRow;   /* interleaved: the whole row of all planes, which the screen's modulo steps over */
    if (!ovgOffx(vp, bm, &offx)) return 0;
    pad = offx < 0 ? -offx : 0;
    ovOffx = offx;
    ovTop = t; ovRows = b - t + 1;
    size = (LONG)ovBpr * ovRows + 2 * pad;
    if (!(ovBuf = AllocMem(size, MEMF_CHIP | MEMF_CLEAR))) return 0;
    ovBuf += pad;
    bc0 = (UWORD)bc; ovDepth = depth;
    n = 1 << depth;
    for (i = 0; i < n; i++) { LONG c = GetRGB4(vp->ColorMap, n + i); back[i] = (UWORD)(c < 0 ? 0 : c); }
    /* AGA: 8 bits a gun through a second, LOCT write; the screen's BPLCON3 (bank and LOCT cleared) around it */
    aga = GfxBase->LibNode.lib_Version >= 39 && (GfxBase->ChipRevBits0 & GFXF_AA_ALICE);
    if (aga) { if ((bc = ovgSysreg(vp, 0x106)) < 0 && (bc = ovgHwreg(0x106)) < 0) bc = 0x0c00; bc3 = (UWORD)bc & ~0xe200; }
    if (aga) for (i = 0; i < n; i++) {
        ULONG t[3];
        GetRGB32(vp->ColorMap, i, 1, t);
        pen24[i] = ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24);
        GetRGB32(vp->ColorMap, n + i, 1, t);
        back24[i] = ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24);
    }
    /* depth 4: the overlay colours 16..31 are the sprite colours (the pointer is 17..19), so in the band the sprites
       read bank 32..47 (BPLCON4 ESPRM/OSPRM 2), loaded with the sprite colours: the pointer keeps its look.
       shortcut: OCS/ECS have no sprite bank, there the pointer in the band shows the overlay colour */
    spr = 0;
    if (aga && depth == 4) {
        if ((bc = ovgSysreg(vp, 0x10c)) < 0 && (bc = ovgHwreg(0x10c)) < 0) bc = 0x0011;
        bc4 = (UWORD)bc;
        if ((bc4 & 0xff) == 0x11) {
            ULONG t[3];
            for (i = 0; i < 16; i++) {
                GetRGB32(vp->ColorMap, 16 + i, 1, t);
                spr24[i] = ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24);
            }
            spr = 1;
        }
    }
    have = 0; alt = NULL; runIns = NULL;
    return 1;
}

static void dropList(void)
{
    if (!list) return;
    Forbid(); vp->UCopIns = prevIns; Permit();
    RethinkDisplay();
    FreeCopList(list->FirstCopList);
    FreeMem(list, sizeof(*list));
    list = NULL; runIns = NULL;
}

void ovMove(struct UCopList *u, UWORD reg, UWORD v) { CMove(u, (APTR)(0xdff000 + reg), v); CBump(u); }   /* P1 */
void ovWait(struct UCopList *u, WORD y) { CWait(u, y >> lace, 0); CBump(u); }

void ovPoint(struct UCopList *u, WORD r)
{
    ULONG p = (ULONG)ovBuf + offx + (LONG)r * ovBpr;
    ovMove(u, 0xe0 + 4 * depth, (UWORD)(p >> 16));
    ovMove(u, 0xe2 + 4 * depth, (UWORD)p);
}

void ovHead(struct UCopList *u)
{
    WORD i;
    if (spr) {   /* colours 32..47 are unused by the screen: loaded before the band, 8 bits a gun */
        ovMove(u, 0x106, bc3 | 0x2000);
        for (i = 0; i < 16; i++) ovMove(u, 0x180 + 2 * i, ovHi(spr24[i]));
        ovMove(u, 0x106, bc3 | 0x2200);
        for (i = 0; i < 16; i++) ovMove(u, 0x180 + 2 * i, ovLo(spr24[i]));
        ovMove(u, 0x106, bc3);
    }
    ovWait(u, ovTop);
    ovMove(u, 0x100, (UWORD)(bc0 + 0x1000));                               /* one more plane */
    if (spr) ovMove(u, 0x10c, (UWORD)((bc4 & 0xff00) | 0x22));
    ovPoint(u, 0);
}

void ovTail(struct UCopList *u)
{
    WORD i, n = 1 << depth;
    ovWait(u, bot + 1);
    ovMove(u, 0x100, bc0);
    if (spr) ovMove(u, 0x10c, bc4);
    for (i = 0; i < n; i++) ovMove(u, 0x180 + 2 * (n + i), back[i]);
    if (aga) {   /* the 12-bit writes set x is xx: the low nibbles back to the exact 24 bits (W235) */
        ovMove(u, 0x106, bc3 | 0x200);
        for (i = 0; i < n; i++) ovMove(u, 0x180 + 2 * (n + i), ovLo(back24[i]));
        ovMove(u, 0x106, bc3);
    }
}

void ovPenLo(struct UCopList *u, UWORD reg, UWORD v, WORD pen)
{
    UWORD lo;
    if (!aga || pen < 0 || pen >= 16 || (lo = ovLo24(v, pen24[pen], pen24[pen])) == v) return;
    ovMove(u, 0x106, bc3 | 0x200);
    ovMove(u, reg, lo);
    ovMove(u, 0x106, bc3);
}

void ovInstall(struct UCopList *u)
{
    struct UCopList *old = list;
    if (!old) prevIns = vp->UCopIns;
    Forbid(); vp->UCopIns = u; Permit();
    RethinkDisplay();
    if (old) { FreeCopList(old->FirstCopList); FreeMem(old, sizeof(*old)); }
    list = u; have = 0; runIns = NULL;
}

/* the band list ovColour and ovLines install: overlay colour n+lp starts at c0 and, with line, changes per overlay
   row to line[r] (lp: the paper pen; vtcon draws its paper in a pen other than 0); the others are pens[i] (the text under the overlay keeps its look), without pens all c0.
   With ink, colour n+ip also changes per row, to ink[r] (the text pen kept readable on each band row).
   0 = no memory, the previous list stays */
static WORD build(ULONG c24, const UWORD *line, const UWORD *pens, const UWORD *ink, WORD ip, WORD lp)
{
    struct UCopList *u;
    struct CopIns *ri;
    WORD i, r, k = 0, n = 1 << depth, nl, ni;
    UWORD c0 = ovHi(c24), cur = c0, curInk, loL, loI;
    if (lp < 0 || lp >= n) lp = 0;
    if (!ink || ip == lp || ip < 0 || ip >= n) ink = NULL;
    if (line) for (r = 1; r < ovRows; r++) if (line[r] != line[r - 1] || (ink && ink[r] != ink[r - 1])) k++;
    if (!(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) return 0;
    UCopperListInit(u, OV_HT + 9 + 3 * n + 7 * k);   /* a row change: wait, 2 moves, on AGA 2 LOCT moves + 2 BPLCON3 */
    ovHead(u);
    ri = u->CopList->CopPtr - 2;   /* ovPoint's two moves, the run ovFlip rewrites */
    for (i = 0; i < n; i++) ovMove(u, 0x180 + 2 * (n + i), ink && i == ip ? ink[0] : i != lp && pens ? pens[i] : c0);
    if (aga) {   /* low nibbles: c24's for its colours; a pen's own colour its exact 24 bits; else x is xx */
        ovMove(u, 0x106, bc3 | 0x200);
        for (i = 0; i < n; i++) ovMove(u, 0x180 + 2 * (n + i), ink && i == ip ? ovLo24(ink[0], pen24[ip], pen24[lp])
            : i != lp && pens ? ovLo24(pens[i], pen24[i], pen24[lp]) : line ? ovLo24(line[0], pen24[lp], pen24[lp]) : ovLo(c24));
        ovMove(u, 0x106, bc3);
    }
    curInk = ink ? ink[0] : 0;
    if (line) for (r = 1; r < ovRows; r++)
        if (line[r] != cur || (ink && ink[r] != curInk)) {
            ovWait(u, ovTop + r);
            nl = line[r] != cur; ni = ink && ink[r] != curInk;
            if (nl) ovMove(u, 0x180 + 2 * (n + lp), cur = line[r]);
            if (ni) ovMove(u, 0x180 + 2 * (n + ip), curInk = ink[r]);
            loL = aga && nl ? ovLo24(cur, pen24[lp], pen24[lp]) : cur;
            loI = aga && ni ? ovLo24(curInk, pen24[ip], pen24[lp]) : curInk;
            if (loL != cur || loI != curInk) {   /* back to a pen's own colour: its exact low nibbles too (LOCT) */
                ovMove(u, 0x106, bc3 | 0x200);
                if (loL != cur) ovMove(u, 0x180 + 2 * (n + lp), loL);
                if (loI != curInk) ovMove(u, 0x180 + 2 * (n + ip), loI);
                ovMove(u, 0x106, bc3);
            }
        }
    ovTail(u);
    CEND(u);
    ovInstall(u);
    if (!line && !pens) {
        runN = ovRunSet(run, depth, aga, bc3, (ULONG)ovBuf + offx, c24);
        runIns = ri; runHw = NULL;
    }
    return 1;
}

void ovColour24(ULONG rgb)
{
    if (!aga) rgb = ovRgb24(ovHi(rgb));   /* 12 bits shown: rebuild only when those change */
    if (!ovBuf || (have && rgb == rgbNow)) return;
    if (build(rgb, NULL, NULL, NULL, 0, 0)) { rgbNow = rgb; have = 1; }
}

void ovColour(UWORD rgb) { ovColour24(ovRgb24(rgb)); }

WORD ovDouble(void)
{
    if (!ovBuf || alt) return alt != NULL;
    if (!(alt = AllocMem(size, MEMF_CHIP | MEMF_CLEAR))) return 0;
    alt += pad;
    return 1;
}

/* Put ovBuf on display through the copper words, in both lists (a later RethinkDisplay merges the user list again).
   The words are rewritten while the beam is above the band, so this frame already fetches the new plane and the old
   one is free at once; no RethinkDisplay. 0 = the run is not where it should be (another screen in front, a list
   merged in between): the caller installs a new list. */
static WORD flipRun(ULONG c24)
{
    UWORD now[2 * OV_RUN];
    struct View *av;
    struct cprlist *h;
    WORD i, ok = 0;
    if (!list || !runIns || lace) return 0;   /* lace: two hardware lists */
    ovRunSet(now, depth, aga, bc3, (ULONG)ovBuf + offx, c24);
    av = GfxBase->ActiView;
    /* 8 lines: the rewrite, and the pointer pair never split by the copper */
    if (av && VBeamPos() >= av->DyOffset + vp->DyOffset + ovTop - 8) WaitTOF();
    Forbid();
    h = (av = GfxBase->ActiView) ? av->LOFCprList : NULL;
    if (h) {
        if (!runHw || h->start != hwAt || !ovRunAt(runHw, run, runN)) {
            hwAt = h->start;
            runHw = ovRunFind(hwAt, h->MaxCount, run, runN);
        }
        if (runHw) {
            for (i = 0; i < runN; i++) runHw[2 * i + 1] = now[2 * i + 1];
            for (i = 0; i < runN; i++) runIns[i].DESTDATA = (WORD)now[2 * i + 1];
            CopyMem(now, run, sizeof(run));
            ok = 1;
        }
    }
    Permit();
    return ok;
}

void ovFlip(UWORD rgb)
{
    UBYTE *b = ovBuf;
    ULONG c24 = ovRgb24(rgb);
    WORD first = !list;
    if (!alt) { ovColour(rgb); return; }
    WaitBlit();   /* the step's last blits are in the plane */
    if (!flipRun(c24)) {
        if (!build(c24, NULL, NULL, NULL, 0, 0)) return;   /* no memory: the shown step stays, the next is drawn over this */
        if (!first) WaitTOF();   /* the new list runs from the next frame: until then the old plane is on display */
    }
    rgbNow = c24; have = 1;
    ovBuf = alt; alt = b;
}

void ovLines(const UWORD *line, const UWORD *pens, const UWORD *ink, WORD ip, WORD lp)
{
    if (ovBuf) build(ovRgb24(line[0]), line, pens, ink, ip, lp);
}

void ovStop(void)
{
    dropList();
    if (alt) { FreeMem(alt - pad, size); alt = NULL; }
    if (ovBuf) { FreeMem(ovBuf - pad, size); ovBuf = NULL; }
    have = 0;
}
