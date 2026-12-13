/* eat.c -- Basic Screen Eat (EAT/S), tier "Screen rows", draft supertype-drafts/effects.js eatPhase and
 * decrunchPhase. An Amiga disk-loader opening (W253): colour 0 flashes per line across the whole screen width on every
 * line of the display, so the border fills above and below the window as well as beside it (W252); the overlay plane
 * (overlay.c) pins the window interior to colour 2^d, which holds the stock background, so the interior stays calm.
 * A cruncher eats the old Shell text cell by cell: the console writes spaces over it (cursor addressing, no grab).
 * Then a Shell line and "Loading...", a decrunch of random stripes, a white flash, a form feed clears the window and
 * the overlay goes; the text then types as real console text.
 *
 * The list leaves its last colour in colour 0, so the border above the first screen line has it too; the system copper
 * loads colour 0 from the ColorMap at the top of every screen. eatStop drops the list, after which that load stands:
 * exact on every exit path, Ctrl-C included.
 * Only V33 calls (overlay.c, GetRGB4); no divides (no C library: -nostdlib).
 * shortcut: the list is rebuilt and RethinkDisplay'd every frame (as rasterbars.c); in-place pokes if a 68000 lags.
 * shortcut: the eat writes every cell of the window's text area, spaces too (no grab to skip them); ~100 frames in all.
 */
#ifndef EAT_HOST
#include <exec/exec.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include "vbcount.h"
#include <graphics/view.h>
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include "overlay.h"
#endif
#include "eat.h"

WORD eatSpan(struct EatPos *p, WORD k, WORD *r, WORD *c)
{
    WORD len, stop;
    if (k < 1 || p->cols < 1 || p->row > p->erow || (p->row == p->erow && p->col >= p->ecol)) return 0;
    stop = p->row == p->erow ? p->ecol : p->cols;
    len = stop - p->col;
    if (len > k) len = k;
    *r = p->row; *c = p->col;
    if ((p->col += len) >= p->cols) { p->col = 0; p->row++; }
    return len;
}

/* the walk over the window's whole text area, w x h pixels in xs x ys cells (no divide); the console unit's cursor
   and extent are not read: under vtcon the ROM unit keeps cu_XCP, cu_YCP at 0, 0 (an empty eat). It stops one cell
   short of the last so the final space cannot wrap and scroll. */
void eatGrid(struct EatPos *p, WORD w, WORD h, WORD xs, WORD ys)
{
    WORD cols = 0, rows = 0;
    if (xs < 1) xs = 8;
    if (ys < 1) ys = 8;
    for (; w >= xs && cols < 160; w -= xs) cols++;
    for (; h >= ys; h -= ys) rows++;
    p->row = 0; p->col = 0; p->cols = cols;
    p->erow = rows ? rows - 1 : 0; p->ecol = rows && cols ? cols - 1 : 0;
}

WORD eatChunk(WORD cells)
{
    WORD k = 3;
    while ((LONG)k * 100 < cells) k++;
    return k;
}

/* the first screen line past the stripes: the end of the beam's frame (beam lines a frame, top: the beam line of screen
   line 0), or of the next screen below this one (next: its first line here, 0 = none; two lines before it graphics
   loads its colours); never inside the window's band, which ends before line band */
WORD eatEnd(WORD beam, WORD top, WORD next, WORD band)
{
    WORD e = beam - top;
    if (next > 0 && next - 2 < e) e = next - 2;
    return e < band ? band : e;
}

#ifndef EAT_HOST
/* the stripes' colours (W253): Workbench 1.3 blue, white, black, orange, then 2.x blue, grey, black, white */
static const UWORD AMI[8] = { 0x05A, 0xFFF, 0x002, 0xF80, 0x68B, 0xAAA, 0x000, 0xFFF };
#define MAXL 1024
static UWORD *line, pens[16], stock0;   /* line: colour 0 per screen line first..end-1, AllocMem'd per run (not BSS) */
static WORD on, n, first, end;
static UWORD rnd = 0x1234;

static UWORD rand16(void) { rnd ^= (UWORD)(rnd << 7); rnd ^= (UWORD)(rnd >> 9); rnd ^= (UWORD)(rnd << 8); return rnd; }

static void colour0(struct UCopList *u, UWORD v) { ovMove(u, 0x180, v); ovPenLo(u, 0x180, v, 0); }

/* colour 0 from line[] where it changes on screen lines r..to-1 */
static void stripes(struct UCopList *u, WORD r, WORD to)
{
    for (; r < to; r++) if (line[r] != line[r - 1]) { ovWait(u, r); colour0(u, line[r]); }
}

/* the list: colour 0 per screen line from line[], the whole display high; in the band overlay colours n..2n-1 = stock
   colour 0 (or bg) and the pens; 0 = no memory, the previous list stays */
static void show(UWORD bg)
{
    struct UCopList *u;
    WORD i, r, k = 0, past = ovTop + ovRows;
    for (r = first + 1; r < end; r++) if (line[r] != line[r - 1]) k++;
    if (!(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) return;
    UCopperListInit(u, OV_HT + 14 + 5 * n + 5 * k + 6);   /* ovPenLo: 3 more per colour write on AGA */
    if (first < ovTop - 2) {   /* not on the two lines before the band: ovHead's sprite colours (AGA) run there */
        ovWait(u, first); colour0(u, line[first]);
        stripes(u, first + 1, ovTop - 2);
    }
    ovHead(u);
    for (i = 0; i < n; i++) { ovMove(u, 0x180 + 2 * (n + i), i ? pens[i] : bg); ovPenLo(u, 0x180 + 2 * (n + i), i ? pens[i] : bg, i); }
    colour0(u, line[ovTop]);
    stripes(u, ovTop + 1, past);
    ovTail(u);
    if (past < end) { colour0(u, line[past]); stripes(u, past + 1, end); }
    CEND(u);
    ovInstall(u);
}

static void say(BPTR out, const char *t) { LONG k = 0; while (t[k]) k++; Write(out, (APTR)t, k); }

/* ESC [ row ; col H, 1-based */
static WORD num(UBYTE *b, WORD v)
{
    WORD k = 0, d = 100, q;
    UBYTE any = 0;
    for (; d >= 1; d = d == 100 ? 10 : d == 10 ? 1 : 0) {
        for (q = 0; v >= d; v -= d) q++;
        if (q || any || d == 1) { b[k++] = (UBYTE)('0' + q); any = 1; }
    }
    return k;
}

WORD eatRun(struct ConUnit *cu, BPTR out, WORD (*wait)(WORD frames))
{
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    struct BitMap *bm = scr->RastPort.BitMap;
    struct EatPos p;
    static UBYTE buf[16 + 3 * 160];
    struct ViewPort *vp = &scr->ViewPort, *v;
    WORD x0, x1, t, b, i, r, c, len, k, ry, f, eaten = 0, next = 0;
    UWORD *mem;
    LONG size;
    UBYTE *row;
    if (on) return 1;
    if (GfxBase->LibNode.lib_Version >= 39 && !(GetBitMapAttr(bm, BMA_FLAGS) & BMF_STANDARD)) return 0;
    ry = scr->ViewPort.RasInfo->RyOffset;
    t = win->TopEdge + win->BorderTop; b = win->TopEdge + win->Height - win->BorderBottom - 1;
    x0 = win->LeftEdge + win->BorderLeft; x1 = win->LeftEdge + win->Width - win->BorderRight - 1;
    if (b - t + 1 > MAXL || x0 < 0 || x1 >= scr->Width || x1 < x0) return 0;
    if (!ovStart(&scr->ViewPort, bm, t - ry, b - ry)) return 0;
    for (v = GfxBase->ActiView->ViewPort; v; v = v->Next)   /* a screen shown below this one keeps its own colours */
        if (v != vp && !(v->Modes & VP_HIDE) && v->DyOffset > vp->DyOffset && (!next || v->DyOffset - vp->DyOffset < next))
            next = v->DyOffset - vp->DyOffset;
    first = ovTop < 0 ? ovTop : 0;
    end = eatEnd(GfxBase->DisplayFlags & PAL ? 312 : 262, (WORD)(GfxBase->ActiView->DyOffset + vp->DyOffset), next, (WORD)(ovTop + ovRows));
    size = (LONG)(end - first) * 2;
    if (!(mem = AllocMem(size, MEMF_PUBLIC))) { ovStop(); return 0; }
    line = mem - first;
    row = ovBuf;
    for (i = x0; i <= x1; i++) row[i >> 3] |= (UBYTE)(0x80 >> (i & 7));
    for (i = 1; i < ovRows; i++) CopyMem(row, ovBuf + (LONG)i * ovBpr, ovBpr);
    n = 1 << bm->Depth;
    for (i = 0; i < n; i++) pens[i] = (UWORD)GetRGB4(scr->ViewPort.ColorMap, i);
    stock0 = pens[0];
    rnd = (UWORD)(VBNOW() | 1);
    on = 1;

    /* hold: the band pinned, colour 0 still stock */
    for (r = first; r < end; r++) line[r] = stock0;
    show(stock0);
    if (wait(40)) goto done;

    /* eat: k cells a frame, the border bands scroll and take their colour from the eat count */
    eatGrid(&p, (WORD)(x1 - x0 + 1), (WORD)(b - t + 1), cu->cu_XRSize, cu->cu_YRSize);
    k = eatChunk((WORD)(p.erow * p.cols + p.ecol));
    for (f = 0;; f++) {
        WORD m = 0, left = k, got = 0;
        while (left > 0 && (len = eatSpan(&p, left, &r, &c)) > 0) {
            buf[m++] = 0x9b; m += num(buf + m, (WORD)(r + 1)); buf[m++] = ';'; m += num(buf + m, (WORD)(c + 1)); buf[m++] = 'H';
            for (i = 0; i < len; i++) buf[m++] = ' ';
            left -= len; got += len;
            Write(out, buf, m); m = 0;
        }
        eaten += got;
        for (r = first; r < end; r++) line[r] = AMI[(eaten + ((r + f * 3) >> 4)) & 7];
        show(stock0);
        if (wait(1)) goto done;
        if (!got) break;
    }

    /* decrunch: "Loading", random stripes 1-4 lines high in Amiga colours, then three white frames */
    say(out, "\014" "1.DF0:> Type readme.txt\nLoading...\n");
    for (f = 0; f < 90; f++) {
        for (r = first; r < end;) {
            UWORD col = AMI[rand16() & 7];
            WORD h = (WORD)(1 + (rand16() & 3));
            for (; h > 0 && r < end; h--) line[r++] = col;
        }
        show(stock0);
        if (wait(1)) goto done;
    }
    for (r = first; r < end; r++) line[r] = 0xFFF;
    show(0xFFF);
    if (wait(3)) goto done;
done:
    say(out, "\014");   /* the eat is this effect's clear */
    FreeMem(mem, size);
    eatStop();
    return 1;
}

void eatStop(void)
{
    ovStop();
    on = 0;
}
#endif
