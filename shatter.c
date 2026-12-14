/*
 * shatter.c -- Shatter and Rebuild effect (SHATTER)
 *
 * Out: the text in the window is grabbed from the screen bitplanes (the console keeps no character map that a client
 * can read) into a one-plane bitmap of its own, one piece per character cell with ink. The console is cleared, and
 * the pieces are blitted into the overlay plane (overlay.c) each frame, blown outward from the text centre with
 * gravity, and cool from the text colour to orange. A covered window (any other layer over it) is not grabbed: the
 * console is only cleared.
 * In: the page (from dotmatrix.c, as FALLINGROWS) is drawn into a one-plane bitmap of its own (rfPage, rowfall.c),
 * and each glyph flies in from a point around the text area to its cell, cubic out (rfEase) over 36 frames, four
 * glyphs a frame starting, white to the text colour. On the last frame every glyph is on its cell; then the console
 * prints the page there and the overlay goes.
 * Each frame clears the overlay's text area and ORs every piece in with BltBitMap (no layers, no clipping: done
 * here). Above 150 pieces on a 68000 it runs at 25 Hz.
 * Each step is drawn into the hidden one of two overlay planes and shown whole (ovFlip, W237).
 * shortcut: without chip memory for the second plane the pieces are redrawn on display and can flicker.
 */

#ifndef SH_HOST
#include <exec/types.h>
#include <exec/exec.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include "vbcount.h"
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/rastport.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
/* -nostdlib has no __divs: one divs.w (quotients here fit a WORD) */
WORD dv(__reg("d0") LONG a, __reg("d1") WORD b) = "\tdivs.w\td1,d0";
#include "overlay.h"
#endif
#include "rowfall.h"
#include "shatter.h"

WORD shEnd(WORD n) { return (WORD)(((n + 3) >> 2) + (RF_DUR2 >> 1) + 2); }

WORD shAt(WORD s, WORD h, WORD f, WORD i)
{
    return (WORD)(s + (((LONG)(WORD)(h - s) * rfEase((WORD)(2 * f - (i >> 1))) + 2048) >> 12));
}

/* the out fall: gravity in 1/256 px a frame per frame, times a (2 on a laced screen, its pixels half as tall);
   SH_OUT caps the loop that runs until every piece is off the window (the worst, the top row thrown fully up,
   leaves a 1024-line window by frame ~165) */
#define SH_G 40
#define SH_OUT 256

/* frames until a piece at y (8.8 px) with speed vy falls to line H or below; SH_OUT + 1 when it never does */
static WORD shGone(LONG y, WORD vy, WORD H, WORD a)
{
    WORD f;
    for (f = 0; f <= SH_OUT && (WORD)(y >> 8) < H; f++) { vy += SH_G * a; y += vy; }
    return f;
}

#ifndef SH_HOST
extern struct ExecBase *SysBase;

/* cos(2 pi k / 64) * 256; sin k = cos (k - 16) */
static const WORD C[64] = {
    256, 255, 251, 245, 237, 226, 213, 198, 181, 162, 142, 121, 98, 74, 50, 25, 0, -25, -50, -74, -98, -121, -142,
    -162, -181, -198, -213, -226, -237, -245, -251, -255, -256, -255, -251, -245, -237, -226, -213, -198, -181, -162,
    -142, -121, -98, -74, -50, -25, 0, 25, 50, 74, 98, 121, 142, 162, 181, 198, 213, 226, 237, 245, 251, 255 };

struct Piece { WORD sx, sy, hx, hy, ax, ay; LONG x, y; WORD vx, vy; };
static struct Piece *P;   /* the pieces, AllocMem'd per run (not BSS: 48 KB taken by every SuperType run) */
static struct BitMap sbm, obm;
static WORD xs, ys, cx0, cx1, oy;
static ULONG seed;

static UWORD rnd(void) { seed = seed * 1103515245UL + 12345UL; return (UWORD)(seed >> 16); }

/* 12-bit mix from a to b, l of 32 */
static UWORD mix(UWORD a, UWORD b, WORD l)
{
    UWORD o = 0;
    WORD s, ca, cb;
    if (l > 32) l = 32;
    for (s = 0; s <= 8; s += 4) {
        ca = (a >> s) & 15; cb = (b >> s) & 15;
        o |= (UWORD)((ca + (((cb - ca) * l) >> 5)) & 15) << s;
    }
    return o;
}

/* text area band of the whole window into the overlay; 1 = on, obm is the overlay plane */
static WORD band(struct ConUnit *cu, WORD H)
{
    struct Screen *scr = cu->cu_Window->WScreen;
    WORD t = cu->cu_Window->TopEdge + cu->cu_YROrigin - scr->ViewPort.RasInfo->RyOffset;
    WORD sw = (scr->Width + 15) & ~15;
    xs = cu->cu_XRSize; ys = cu->cu_YRSize;
    cx0 = cu->cu_Window->LeftEdge + cu->cu_XROrigin; cx1 = cx0 + (cu->cu_XMax + 1) * xs;
    if (cx0 < 0) cx0 = 0;
    if (cx1 > sw) cx1 = sw;
    if (cx1 <= cx0 || !ovStartRows(&scr->ViewPort, scr->RastPort.BitMap, t, t + H - 1, OV_SOFT)) return 0;
    oy = t - ovTop;   /* overlay row of text line 0 */
    InitBitMap(&obm, 1, ovBpr * 8, ovRows);
    ovDouble();
    seed ^= (ULONG)VBNOW();
    return 1;
}

/* the plane to draw in, emptied: after every ovFlip another one */
static void clear(void) { obm.Planes[0] = ovBuf; BltBitMap(&obm, cx0, 0, &obm, cx0, 0, cx1 - cx0, ovRows, 0x00, 1, NULL); }

/* the piece at source (sx, sy) to text position (dx, dy): ORed in, clipped to the text area and the band */
static void put(WORD sx, WORD sy, WORD dx, WORD dy)
{
    WORD w = xs, h = ys;
    dy += oy;
    if (dx < cx0) { w -= cx0 - dx; sx += cx0 - dx; dx = cx0; }
    if (dx + w > cx1) w = cx1 - dx;
    if (dy < 0) { h += dy; sy -= dy; dy = 0; }
    if (dy + h > ovRows) h = ovRows - dy;
    if (w > 0 && h > 0) BltBitMap(&sbm, sx, sy, &obm, dx, dy, w, h, 0xe0, 1, NULL);
}

/* 25 Hz above 150 pieces on a 68000, else 50 */
static WORD step(WORD n) { return (WORD)(n > 150 && !(SysBase->AttnFlags & AFF_68020) ? 2 : 1); }

/* any bit set in line y of pl from x to x + w - 1 */
static WORD ink(const UBYTE *pl, WORD bpr, WORD x, WORD w, WORD y)
{
    const UBYTE *s = pl + (LONG)y * bpr;
    WORD b = x >> 3, e = (x + w - 1) >> 3;
    UBYTE m = (UBYTE)(0xff >> (x & 7)), me = (UBYTE)(0xff << (7 - ((x + w - 1) & 7)));
    if (b == e) return (s[b] & m & me) != 0;
    if (s[b] & m) return 1;
    for (b++; b < e; b++) if (s[b]) return 1;
    return (s[e] & me) != 0;
}

/* the window's layer has one clip rect, its own, uncovered */
static WORD bare(struct Layer *l)
{
    struct ClipRect *c;
    WORD r;
    LockLayerRom(l);
    c = l->ClipRect;
    r = c && !c->Next && !c->obscured && c->bounds.MinX == l->bounds.MinX && c->bounds.MinY == l->bounds.MinY &&
        c->bounds.MaxX == l->bounds.MaxX && c->bounds.MaxY == l->bounds.MaxY;
    UnlockLayerRom(l);
    return r;
}

void shOut(struct ConUnit *cu, BPTR out, WORD bpen, UWORD fg, WORD (*wait)(WORD))
{
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    struct BitMap *bm = scr->RastPort.BitMap;
    WORD W = (cu->cu_XMax + 1) * cu->cu_XRSize, H = (cu->cu_YMax + 1) * cu->cu_YRSize;
    WORD T = win->TopEdge + cu->cu_YROrigin, sw = (scr->Width + 15) & ~15, wl = win->LeftEdge, wt = win->TopEdge;
    WORD n = 0, r, c, y, b, b0, b1, p, f, g, st, live, hw = W >> 1, hh = H >> 1, dx, dy;
    WORD a = (scr->ViewPort.Modes & LACE) ? 2 : 1;   /* vertical speeds in lines: a laced line is half as tall */
    PLANEPTR pl = NULL;
    UBYTE *d, m0, m1;
    LONG np = (LONG)(cu->cu_XMax + 1) * (cu->cu_YMax + 1), psz;

    ovSync();   /* the text to grab is on screen */
    if (np > SH_MAX) np = SH_MAX;
    psz = np * sizeof(*P);   /* every cell with ink is one piece */
    /* no memory for the pieces: as a covered window, the console is only cleared */
    if (bare(win->WLayer) && T >= 0 && T + H <= bm->Rows && (P = AllocMem(psz, MEMF_PUBLIC)) && (pl = AllocRaster(sw, H))) {
        InitBitMap(&sbm, 1, sw, H); sbm.Planes[0] = pl;
        BltClear(pl, RASSIZE(sw, H), 0);
        WaitBlit();
        xs = cu->cu_XRSize; ys = cu->cu_YRSize;
        cx0 = win->LeftEdge + cu->cu_XROrigin; cx1 = cx0 + W;
        if (cx0 < 0) cx0 = 0;
        if (cx1 > sw) cx1 = sw;
        b0 = cx0 >> 3; b1 = (cx1 - 1) >> 3;
        m0 = (UBYTE)(0xff >> (cx0 & 7)); m1 = (UBYTE)(0xff << (7 - ((cx1 - 1) & 7)));
        /* ink = any plane differing from the background pen; line y of the grab is screen line T + y */
        for (y = 0; cx1 > cx0 && y < H; y++) {
            d = pl + (LONG)y * sbm.BytesPerRow;
            for (p = 0; p < bm->Depth; p++) {
                const UBYTE *s = bm->Planes[p] + (LONG)(T + y) * bm->BytesPerRow;
                UBYTE k = (UBYTE)((bpen >> p) & 1 ? 0xff : 0);
                for (b = b0; b <= b1; b++) d[b] |= s[b] ^ k;
            }
            d[b0] &= m0; d[b1] &= m1;
        }
        for (r = 0; cx1 > cx0 && r <= cu->cu_YMax; r++)
            for (c = 0; c <= cu->cu_XMax && n < np; c++) {
                WORD x = win->LeftEdge + cu->cu_XROrigin + c * xs;
                if (x < cx0 || x + xs > cx1) continue;
                for (y = r * ys; y < (r + 1) * ys && !ink(pl, sbm.BytesPerRow, x, xs, y); y++) ;
                if (y == (r + 1) * ys) continue;
                P[n].sx = x; P[n].sy = r * ys;
                P[n].x = (LONG)x << 8; P[n].y = (LONG)(r * ys) << 8;
                /* outward from the centre, faster at the edge, a little upward, jittered */
                dx = x + (xs >> 1) - cx0 - hw; dy = r * ys + (ys >> 1) - hh;
                P[n].vx = (WORD)(dv((LONG)dx * 1024, hw ? hw : 1) + (WORD)(rnd() & 511) - 256);
                P[n].vy = (WORD)((dv((LONG)dy * 768, hh ? hh : 1) - 384 - (WORD)(rnd() & 511)) * a);
                n++;
            }
    }
    if (n && !band(cu, H)) n = 0;
    if (n) {   /* the pieces on the overlay where the text is, then the console clears under them */
        clear();
        for (r = 0; r < n; r++) put(P[r].sx, P[r].sy, P[r].sx, P[r].sy);
        ovFlip(fg); WaitTOF();
    }
    Write(out, (APTR)ST_CLS, sizeof(ST_CLS) - 1);
    ovResync();   /* soft overlay: the clear took the drawn pieces too */
    st = step(n);
    fxSync();
    for (f = st, g = 0; n && f <= SH_OUT; g = f, f = fxNext(f, st, SH_OUT)) {   /* until no piece is left */
        clear();
        for (r = 0, live = 0; r < n; r++) {
            WORD x, yy;
            WORD t;
            for (t = g; t < f; t += st) {   /* the steps passed over too */
                P[r].vy += SH_G * a * st;
                P[r].x += (LONG)P[r].vx * st; P[r].y += (LONG)P[r].vy * st;
            }
            x = (WORD)(P[r].x >> 8); yy = (WORD)(P[r].y >> 8);
            if (x + xs <= cx0 || x >= cx1 || yy >= H || yy + ys <= -oy) continue;
            put(P[r].sx, P[r].sy, x, yy);
            live++;
        }
        if (!live || wait(st) || win->LeftEdge != wl || win->TopEdge != wt) break;
        ovFlip(mix(fg, 0xf80, f >> 1));   /* right after the wait: the beam is above the band */
    }
    if (n) { WaitTOF(); ovOff(); ovStop(); }   /* soft overlay: the pieces still in flight */
    if (pl) { WaitBlit(); FreeRaster(pl, sw, H); }
    if (P) { FreeMem(P, psz); P = NULL; }
}

void shIn(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg,
          WORD (*wait)(WORD), void (*land)(void))
{
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    WORD H = R * cu->cu_YRSize, HA = (cu->cu_YMax + 1) * cu->cu_YRSize, sw = (scr->Width + 15) & ~15;
    WORD W, i, n = 0, f, end, st, a, wl = win->LeftEdge, wt = win->TopEdge, mx, my;
    WORD cap = len < SH_MAX ? len : SH_MAX;
    LONG psz = (LONG)(cap > 0 ? cap : 1) * sizeof(*P);
    PLANEPTR pl;

    if (!(P = AllocMem(psz, MEMF_PUBLIC))) { land(); return; }
    if (!(pl = rfPage(cu, page, pos, len, sw, H, &sbm))) { FreeMem(P, psz); P = NULL; land(); return; }
    if (!band(cu, HA)) { FreeRaster(pl, sw, H); FreeMem(P, psz); P = NULL; land(); return; }
    W = cx1 - cx0; mx = cx0 + (W >> 1); my = HA >> 1;
    for (i = 0; i < len && n < cap; i++) {
        WORD x;
        if (pos[i] == 0xffff || page[i] == ' ') continue;
        x = win->LeftEdge + cu->cu_XROrigin + (pos[i] & 0xff) * xs;   /* as rfPage drew it */
        if (x < cx0 || x + xs > cx1) continue;
        P[n].sx = x; P[n].sy = (pos[i] >> 8) * ys;
        P[n].hx = x; P[n].hy = (r0 + (pos[i] >> 8)) * ys;
        a = (WORD)(rnd() & 63);   /* from a point on an ellipse round the text area */
        P[n].ax = (WORD)(mx + (((LONG)C[a] * ((W * 13) >> 4)) >> 8));
        P[n].ay = (WORD)(my + (((LONG)C[(a - 16) & 63] * ((HA * 5) >> 2)) >> 8));
        n++;
    }
    end = shEnd(n); st = step(n);
    ovFlip(0xfff);   /* the empty plane */
    fxSync();
    for (f = st < end ? st : end; n; f = fxNext(f, st, end)) {   /* the last frame is always drawn: every glyph home */
        clear();
        for (i = 0; i < n; i++)
            put(P[i].sx, P[i].sy, shAt(P[i].ax, P[i].hx, f, i), shAt(P[i].ay, P[i].hy, f, i));
        if (wait(st) || win->LeftEdge != wl || win->TopEdge != wt) break;
        ovFlip(mix(0xfff, fg, dv((LONG)f << 5, end)));
        if (f == end) break;
    }
    land();   /* the real text, where the drawn one is */
    WaitTOF(); WaitTOF();
    ovStop();
    FreeRaster(pl, sw, H);
    FreeMem(P, psz); P = NULL;
}
#endif
