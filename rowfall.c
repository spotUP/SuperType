/* rowfall.c -- Falling Rows (FALLINGROWS, plan section 4 "row fall", owner OK on the browser draft 2026-11-29,
 * supertype-drafts/effects.js rowFallIn). CARRY text model: the console prints nothing while the rows
 * fall; the glyphs are drawn into the overlay plane (overlay.c), each 1-pixel row of the page drops from above the
 * window and eases onto its line with cubic out, the lowest row first, one row every 1.5 frames, 36 frames each.
 * The overlay colour goes from white to the text colour, 8 bits a gun on AGA (ovColour24), 12 on OCS/ECS.
 * Page step (owner 2026-11-30): a page that would scroll the window first lets the window's rows fall out of its
 * bottom (rfOut, cubic in, the lowest row first), then the window is cleared and the page falls in from the top. On the last frame the console prints the page and the
 * overlay goes off, so the real text replaces the drawn one in the same place.
 *
 * Layout comes from dotmatrix.c (the page buffer, its cell positions and the room-making); this file only draws.
 * Bold, italic and underline escapes (SGR 1/3/4, 22/23/24 off, 0 reset) fall in their style (rfStyle); tabs need
 * nothing here, lay() already put the glyphs after them in their tab-stop cells and the console draws nothing for a tab.
 * shortcut: the overlay is one plane in one colour, so colour and inverse SGR show only when the page lands.
 */
#ifndef RF_HOST
#include <exec/types.h>
#include <exec/exec.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <graphics/gfxbase.h>
#include <proto/graphics.h>
#include "overlay.h"
#include "copperletters.h"
#endif
#include "rowfall.h"

/* E[k] = round(4096 * (1 - (1 - k / 72)^3)), cubic out in half frames: no floating point, no divide */
static const UWORD E[RF_DUR2 + 1] = {
    0, 168, 332, 491, 645, 795, 941, 1082, 1219, 1352, 1481, 1605, 1726, 1842, 1955, 2064, 2169, 2270, 2368, 2462,
    2553, 2640, 2724, 2805, 2882, 2957, 3028, 3096, 3161, 3223, 3283, 3340, 3394, 3445, 3494, 3540, 3584, 3625, 3665,
    3702, 3736, 3769, 3800, 3828, 3855, 3880, 3903, 3925, 3944, 3962, 3979, 3994, 4008, 4021, 4032, 4042, 4051, 4059,
    4066, 4072, 4077, 4081, 4085, 4088, 4090, 4092, 4094, 4095, 4095, 4096, 4096, 4096, 4096 };

/* draft: yy = TY + round(y - (y + 8) * (1 - ease(p))); so the drop is (yt + 8) * (1 - ease), starting 8 lines above */
WORD rfDrop(WORD yt, WORD k)
{
    if (k <= 0) return yt + 8;
    if (k >= RF_DUR2) return 0;
    return (WORD)(((LONG)(WORD)(yt + 8) * (WORD)(4096 - E[k]) + 2048) >> 12);
}

WORD rfEnd(WORD n) { return (WORD)((RF_GAP3 * n + RF_DUR2 + 1) >> 1); }

WORD rfEase(WORD k) { return k <= 0 ? 0 : k >= RF_DUR2 ? 4096 : (WORD)E[k]; }

/* fall-out: cubic in, the mirror of the fall-in (4096 - E[72 - k] = 4096 (k / 72)^3) */
WORD rfOutDrop(WORD dist, WORD k)
{
    if (k <= 0) return 0;
    if (k >= RF_DUR2) return dist;
    return (WORD)(((LONG)dist * (WORD)(4096 - E[RF_DUR2 - k]) + 2048) >> 12);
}

WORD rfPaged(WORD ycp, WORD R, WORD ymax) { return (WORD)(ycp + R - 1 > ymax); }

WORD rfClick;

static UBYTE sEsc, sSt, sNew, sBad;
static WORD sN;

/* one SGR number into the pending style */
static void sgr(void)
{
    if (sN == 0) sNew = 0;
    else if (sN == 1) sNew |= 2; else if (sN == 3) sNew |= 4; else if (sN == 4) sNew |= 1;
    else if (sN == 22) sNew &= ~2; else if (sN == 23) sNew &= ~4; else if (sN == 24) sNew &= ~1;
    sN = 0;
}

UBYTE rfStyle(UBYTE c)
{
    /* the escape ends where dotmatrix.c lay() ends it: a byte 0x40..0x7e other than '[' */
    if (!sEsc) { if (c == 0x1b || c == 0x9b) { sEsc = c == 0x9b ? 2 : 1; sN = 0; sNew = sSt; sBad = 0; } return sSt; }
    if (sEsc == 1) { sEsc = c == '[' ? 2 : 0; return sSt; }
    if (c >= '0' && c <= '9') { if (sN < 1000) sN = (WORD)(sN * 10 + c - '0'); return sSt; }
    if (c == ';') { sgr(); return sSt; }
    if (c < 0x40 || c > 0x7e) { sBad = 1; return sSt; }   /* "ESC[>1m" is the fill pen, not bold */
    sEsc = 0;
    if (c == 'm' && !sBad) { sgr(); sSt = sNew; }
    return sSt;
}

WORD rfRelease(WORD pressed, WORD *down)
{
    if (pressed) { *down = 1; return 0; }
    return *down;
}

WORD rfBar(WORD w, WORD f, WORD frames)
{
    if (f <= 0) return w;
    if (f >= frames) return 0;
    {
        /* floor(w * (frames - f) / frames) by subtraction: -nostdlib has no __divs; needs w * frames < 65536 */
        UWORD n = (UWORD)w * (UWORD)(frames - f);
        WORD q = 0;
        while (n >= (UWORD)frames) { n -= (UWORD)frames; q++; }
        return q;
    }
}

/* 24-bit mix from white (l 0) to fg (l 256), rounded */
ULONG rfMix24(ULONG fg, WORD l)
{
    ULONG o = 0;
    WORD s, c;
    for (s = 0; s <= 16; s += 8) {
        c = (WORD)((fg >> s) & 255);
        o |= (ULONG)(UWORD)(255 + (WORD)(((LONG)(WORD)(c - 255) * l + 128) >> 8)) << s;
    }
    return o;
}

#ifndef RF_HOST
#define MAXLINES 1024
/* per page line, in one block AllocMem'd per run (not BSS: 5 KB taken by every SuperType run) */
static UWORD *lines;   /* page lines with ink, lowest first */
static WORD *was;      /* overlay row each line was drawn on, -1 none */
static UBYTE *done;    /* drawn on its own line: never touched again */

static WORD lget(WORD H)
{
    if (!(lines = AllocMem(5L * H, MEMF_PUBLIC))) return 0;
    was = (WORD *)(lines + H); done = (UBYTE *)(was + H);
    return 1;
}

static void lfree(WORD H) { FreeMem(lines, 5L * H); }

/* one page line (source row sr) to overlay row orow, bytes b0..b1 */
static void put(const UBYTE *src, WORD sbpr, WORD sr, WORD orow, WORD b0, WORD b1)
{
    const UBYTE *s = src + (LONG)sr * sbpr;
    UBYTE *d = ovBuf + (LONG)orow * ovBpr;
    WORD b;
    for (b = b0; b <= b1; b++) d[b] |= s[b];
}

static void wipe(WORD orow, WORD b0, WORD b1)
{
    UBYTE *d = ovBuf + (LONG)orow * ovBpr;
    WORD b;
    for (b = b0; b <= b1; b++) d[b] = 0;
}

/* 12-bit mix from white to fg, l of 32 (also vector.c) */
UWORD rfMix(UWORD fg, WORD l)
{
    UWORD o = 0;
    WORD s, w, c;
    for (s = 0; s <= 8; s += 4) {
        c = (fg >> s) & 15; w = 15;
        o |= (UWORD)((w + (((c - w) * l) >> 5)) & 15) << s;
    }
    return o;
}

/* the text pen, measured from the window's pixels (clPens): vtcon keeps the unit's cu_FgPen at 1, not the pen it
   draws with, so a fall in cu_FgPen's colour changed colour where the console's real text took over (the white
   blink between pages). The last measure is kept for a blank window (the first page after the clear), and returned
   (-1: none yet); COPPERLETTERS takes it too. The paper is measured on a blank window too: after the clear it is the
   paper BLACK set, which vtcon's unit does not show either. */
static WORD pen = -1;
WORD rfPaper = -1;   /* the paper pen of that measure */

WORD rfProbe(struct ConUnit *cu)
{
    struct Window *win = cu->cu_Window;
    struct BitMap *bm = win->WScreen->RastPort.BitMap;
    WORD bg, p, x0 = win->LeftEdge + win->BorderLeft, x1 = win->LeftEdge + win->Width - win->BorderRight - 1;
    WORD T = win->TopEdge + win->BorderTop, H = win->Height - win->BorderTop - win->BorderBottom;
    if (bm->Depth > 8 || H <= 0 || T < 0 || x0 < 0 || (x1 >> 3) >= bm->BytesPerRow || (x1 >> 3) <= ((x0 + 7) >> 3)) return pen;
    p = clMeasure(bm->Planes, bm->Depth, bm->BytesPerRow, (LONG)T * bm->BytesPerRow, H, (x0 + 7) >> 3, (x1 >> 3) - 1,
                  (LONG)cu->cu_XRSize * cu->cu_YRSize, &bg);   /* the ROM console's cursor cell is skipped (clPens) */
    rfPaper = bg;
    if (p >= 0) pen = p;
    return pen;
}

/* the text pen's colour as 24 bits: GetRGB32 on V39+, else the 12-bit fg widened */
static ULONG fg24(struct ConUnit *cu, UWORD fg)
{
    ULONG t[3];
    rfProbe(cu);
    if (GfxBase->LibNode.lib_Version < 39) return pen < 0 ? ovRgb24(fg) : ovRgb24((UWORD)GetRGB4(cu->cu_Window->WScreen->ViewPort.ColorMap, pen));
    GetRGB32(cu->cu_Window->WScreen->ViewPort.ColorMap, pen < 0 ? cu->cu_FgPen : pen, 1, t);
    return ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24);
}

/* page step hold: the full page stays as it is RF_HOLD frames (or, CLICK, until the left mouse button is pressed and
   let go), a bar on the window's bottom two lines in the overlay shrinking to nothing (CLICK: full until the click);
   b0 < 0: no overlay, no bar. 1 = wait() stopped it */
static WORD hold(WORD b0, WORD b1, WORD H, WORD (*wait)(WORD))
{
    volatile UBYTE *pra = (volatile UBYTE *)0xbfe001;   /* CIA-A PRA bit 6: 0 = left mouse button down */
    WORD f, w = b1 - b0 + 1, x, y, down = 0, k;
    for (f = 0; rfClick || f < RF_HOLD; f++) {
        if (b0 >= 0 && H >= 2) for (y = H - 2; y < H; y++) {
            k = rfClick ? w : rfBar(w, f, RF_HOLD);
            for (x = 0; x < w; x++) ovBuf[(LONG)y * ovBpr + b0 + x] = x < k ? 0xff : 0;
        }
        if (wait(1)) return 1;
        if (rfClick && rfRelease((WORD)!(*pra & 0x40), &down)) break;
    }
    if (b0 >= 0 && H >= 2) for (y = H - 2; y < H; y++) wipe(y, b0, b1);
    return 0;
}

WORD rfOut(struct ConUnit *cu, UWORD fg, WORD (*wait)(WORD), void (*clear)(void))
{
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    struct BitMap *bm = scr->RastPort.BitMap, sbm;
    PLANEPTR pl;
    /* the whole window interior, not the unit's text area: vtcon's unit keeps the ROM origin and cell, so a column
       or row its renderer draws outside them stayed behind; whatever is in the window falls */
    WORD x0 = win->LeftEdge + win->BorderLeft, x1 = win->LeftEdge + win->Width - win->BorderRight - 1;
    WORD T = win->TopEdge + win->BorderTop, H = win->Height - win->BorderTop - win->BorderBottom;
    WORD sw = (scr->Width + 15) & ~15, sbpr;
    WORD b0, b1, b, i, n = 0, y, f, end, k, yy, p, d = bm->Depth, bg = cu->cu_BgPen, stop = 0;
    UBYTE m0, m1, ink, *row;
    b0 = x0 >> 3; b1 = x1 >> 3;
    if (b1 >= (sw >> 3)) { b1 = (sw >> 3) - 1; x1 = sw - 1; }
    m0 = (UBYTE)(0xff >> (x0 & 7)); m1 = (UBYTE)(0xff << (7 - (x1 & 7)));
    if (H <= 0 || x1 < x0 || H > MAXLINES || T < 0 || T + H > scr->Height || x0 < 0 || !(pl = AllocRaster(sw, H))) {
        stop = hold(-1, 0, 0, wait); clear(); return stop;
    }
    if (!lget(H)) { FreeRaster(pl, sw, H); stop = hold(-1, 0, 0, wait); clear(); return stop; }
    InitBitMap(&sbm, 1, sw, H); sbm.Planes[0] = pl; sbpr = sbm.BytesPerRow;
    BltClear(pl, RASSIZE(sw, H), 0); WaitBlit();
    /* the paper vtcon really draws (rfProbe): its unit keeps cu_BgPen at 0 while the paper is a pen of its own (9 on AGA),
       so every paper pixel counted as ink and the whole window fell as one block */
    if (rfProbe(cu) >= 0 && rfPaper >= 0 && rfPaper < (1 << d)) bg = rfPaper;
    for (y = H - 1; y >= 0; y--) {   /* every pixel not in the background pen is ink; lowest line first */
        UBYTE any = 0;
        row = pl + (LONG)y * sbpr;
        for (b = b0; b <= b1; b++) {
            for (ink = 0, p = 0; p < d; p++) {
                UBYTE v = bm->Planes[p][(LONG)(T + y) * bm->BytesPerRow + b];
                ink |= ((bg >> p) & 1) ? (UBYTE)~v : v;
            }
            if (b == b0) ink &= m0;
            if (b == b1) ink &= m1;
            any |= row[b] = ink;
        }
        if (any) { lines[n] = y; done[n] = 0; was[n++] = y; }
    }
    if (!n || !ovStart(&scr->ViewPort, bm, T - scr->ViewPort.RasInfo->RyOffset, T - scr->ViewPort.RasInfo->RyOffset + H - 1)) {
        lfree(H); FreeRaster(pl, sw, H);
        stop = n ? hold(-1, 0, 0, wait) : 0;
        clear(); return stop;
    }
    ovColour24(fg24(cu, fg));
    if (hold(b0 + 1, b1 - 1, H, wait)) {   /* the bar inside the edge bytes: none over the border */ ovStop(); lfree(H); FreeRaster(pl, sw, H); clear(); return 1; }
    for (i = 0; i < n; i++) put(pl, sbpr, lines[i], lines[i], b0, b1);   /* the window as it is, in the overlay */
    WaitTOF(); WaitTOF();   /* the overlay is on the screen before the text goes */
    clear();
    end = rfEnd(n);
    for (f = 1; f <= end && !stop; f++) {
        for (i = 0; i < n && 2 * f - RF_GAP3 * i > 0; i++) if (!done[i]) wipe(was[i], b0, b1);
        for (i = 0; i < n; i++) {
            k = 2 * f - RF_GAP3 * i;
            if (k <= 0) break;   /* later rows still rest */
            if (done[i]) continue;
            yy = lines[i] + rfOutDrop(H - lines[i], k);
            if (yy >= H) { done[i] = 1; continue; }   /* out of the window's bottom */
            put(pl, sbpr, lines[i], yy, b0, b1);
            was[i] = yy;
        }
        stop = wait(1);
    }
    ovStop();
    lfree(H);
    FreeRaster(pl, sw, H);
    return stop;
}

PLANEPTR rfPage(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD sw, WORD H, struct BitMap *bm)
{
    struct RastPort rp;
    PLANEPTR pl;
    WORD xs = cu->cu_XRSize, ys = cu->cu_YRSize, x0 = cu->cu_Window->LeftEdge + cu->cu_XROrigin, i, x;
    UBYTE ch, st, cs = 0;
    if (!(pl = AllocRaster(sw, H))) return NULL;
    InitBitMap(bm, 1, sw, H); bm->Planes[0] = pl;
    BltClear(pl, RASSIZE(sw, H), 0);
    InitRastPort(&rp); rp.BitMap = bm;
    SetFont(&rp, cu->cu_Font); SetAPen(&rp, 1); SetDrMd(&rp, JAM1);
    for (i = 0; i < len; i++) {
        st = rfStyle(page[i]);
        if (pos[i] == 0xffff) continue;
        x = x0 + (pos[i] & 0xff) * xs;
        if (x < 0 || x + xs > sw) continue;
        if (st != cs) cs = (UBYTE)SetSoftStyle(&rp, st, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
        ch = page[i];
        Move(&rp, x, (pos[i] >> 8) * ys + rp.TxBaseline);
        Text(&rp, (STRPTR)&ch, 1);
    }
    WaitBlit();
    return pl;
}

void rfRun(struct ConUnit *cu, const UBYTE *page, const UWORD *pos, WORD len, WORD r0, WORD R, UWORD fg,
           WORD (*wait)(WORD), void (*land)(void))
{
    struct Window *win = cu->cu_Window;
    struct Screen *scr = win->WScreen;
    struct BitMap sbm;
    PLANEPTR pl;
    WORD xs = cu->cu_XRSize, ys = cu->cu_YRSize, x0 = win->LeftEdge + cu->cu_XROrigin;
    WORD T = win->TopEdge + cu->cu_YROrigin, H = R * ys, sw = (scr->Width + 15) & ~15, sbpr;
    WORD wl = win->LeftEdge, wt = win->TopEdge, b0, b1, i, n = 0, f, end, lo, k, yt, yy, acc = 0, lvl = 0;
    ULONG fc = fg24(cu, fg);

    b0 = x0 >> 3; b1 = (x0 + (cu->cu_XMax + 1) * xs - 1) >> 3;
    if (b1 >= (sw >> 3)) b1 = (sw >> 3) - 1;
    if (H > MAXLINES || !(pl = rfPage(cu, page, pos, len, sw, H, &sbm))) { land(); return; }
    if (!lget(H)) { FreeRaster(pl, sw, H); land(); return; }
    sbpr = sbm.BytesPerRow;
    for (yt = H - 1; yt >= 0; yt--) {   /* lowest ink line first */
        const UBYTE *s = pl + (LONG)yt * sbpr;
        for (i = b0; i <= b1 && !s[i]; i++) ;
        if (i <= b1) { lines[n] = yt; done[n] = 0; was[n++] = -1; }
    }
    /* band: from the window's text top to the page's last line; the top is in viewport lines */
    if (!n || !ovStart(&scr->ViewPort, scr->RastPort.BitMap, T - scr->ViewPort.RasInfo->RyOffset,
                       T - scr->ViewPort.RasInfo->RyOffset + (r0 * ys) + H - 1)) {
        lfree(H); FreeRaster(pl, sw, H); land(); return;
    }
    end = rfEnd(n);
    ovColour24(0xffffff);
    for (f = 1, lo = 0; f <= end; f++) {
        /* lvl = min(256, 256 * 1.4 * f / end) by adding 358 a frame, no divide: a step every frame, not every 2-3 */
        for (acc += 358; acc >= end && lvl < 256; acc -= end) lvl++;
        /* wipe every moving row first, then draw: two falling rows may share an overlay row this frame */
        for (i = lo; i < n; i++) if (was[i] >= 0 && !done[i]) wipe(was[i], b0, b1);
        for (i = lo; i < n; i++) {
            k = 2 * f - RF_GAP3 * i;
            if (k <= 0) break;   /* later rows have not started */
            if (done[i]) continue;
            yt = r0 * ys + lines[i];
            yy = yt - rfDrop(yt, k);
            if (yy < 0) { was[i] = -1; continue; }   /* above the window's text top */
            put(pl, sbpr, lines[i], yy, b0, b1);
            was[i] = yy;
            done[i] = k >= RF_DUR2;
        }
        while (lo < n && done[lo]) lo++;
        ovColour24(rfMix24(fc, lvl));
        if (wait(1) || win->LeftEdge != wl || win->TopEdge != wt) break;
    }
    land();   /* the real text, where the drawn one is */
    WaitTOF(); WaitTOF();
    ovStop();
    lfree(H);
    FreeRaster(pl, sw, H);
}
#endif
