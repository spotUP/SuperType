/* dotmatrix.c -- Dot Matrix Printer (PRINTER/S), plan 2.1 and Phase 1 "without sound, on the pen method".
 *
 * Mask text model (plan 0.3): a page of text is written to the console at once, so it is real console text from
 * the first frame. A user copper list paints the console's text pen in the background colour on the scanlines of
 * the page rows that are not printed yet, so the page is invisible. A print head sweeps each row, left to right
 * and right to left in turn (bidirectional, as a real printer): on the head's row the copper switches the pen
 * mid-scanline, the printed part shows the stock colour, a band of INK cells at the head shows the ribbon colour.
 * Removing the copper list shows the whole page, so Ctrl-C, Ctrl-D and every failed check simply drop it.
 *
 * A page is at most the window's rows minus one. Before a page is written the console makes room for it (newlines,
 * then cursor up), so the page never scrolls while it is masked. The written page is checked against the layout
 * computed here (cursor row and column); a mismatch drops the mask at once.
 *
 * Scanner Beam (SCANNER/S, plan 2.1, draft effects.js 'scanner-beam') is a variant of the same page pipeline: the
 * plan's overlay plane coloured as background is done here on the pen method too (no 17 KB chip plane). Below a
 * beam moving down the page the text pen is the background colour; at and above it the copper paints the draft's
 * beam glow and phosphor afterglow into the background and text pen per scanline (beamLine), fading to the stock
 * colours 40 lines above the beam. Dropping the list shows the page, as for the printer.
 * shortcut: text in other pens (escape colours) is not hidden under the beam; add those pens to beam() if seen.
 *
 * Only V33 (Kickstart 1.3) graphics calls: UCopperListInit, CWait/CMove/CBump (the CWAIT/CMOVE macros),
 * FreeCopList, RethinkDisplay, WaitTOF, GetRGB4. Colours are 12 bits: on AGA a write with LOCT=0 sets both
 * nibbles, which equals the stock colour on every 12-bit palette.
 * PRINTER on AGA writes the text pen's and paper's 24-bit colours (LOCT halves, cset), as REVEAL's copper styles.
 * PRINTER on AGA screens up to 32 colours does not change a colour mid-line at all: two bank copies of the palette
 * (pen = paper, pen = ink) are loaded once per frame and the zones switch with one BPLCON4 move each (maskZones).
 * shortcut: SCANNER's copper fallback (beam) still writes 12 bits; it runs only off AGA's overlay path.
 * shortcut: escape sequences that move the cursor break the layout; the check then drops the mask (no effect).
 */
#ifndef DM_HOST
#include <exec/exec.h>
#include <dos/dos.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "dotmatrix.h"
#include "rowfall.h"
#include "barrel.h"
#include "wobble.h"
#include "shatter.h"
#include "vector.h"
#include "reveal.h"
#include "overlay.h"
#include "vbcount.h"
#endif
#include "waitrow.h"

#define MAXROWS 64
#define STEP 8    /* cells the head moves per frame at SPEED 100 (was 4: owner asked for faster) */
#define INK 8     /* cells behind the head in the ribbon colour: = STEP, so every cell shows the ribbon one frame */
#define INKRGB 0xf22
/* lores pixels a copper move lands right of its wait. 3.x: Happy Cursor's rig measurement (FS-UAE). graphics < 36
   (KS 1.3 rig 31, P4 2026-11-28): background writes at h 0x3E lose the 2 hires left border, h 0x40 keep it, so the
   move lands 2..5 lores right of its wait there; 4 centres it (P3: 7 lores left of the 3.x model) */
#define LEAD 11
#define LEAD13 4

/* page layout: the console cell each byte lands on */
#define PAGE 2048
#ifdef DM_HOST
static UBYTE page[PAGE];
static UWORD pos[PAGE];
#else
/* page and pos: one block of 3 x PAGE AllocMem'd in dmStart and freed in dmStop (not BSS: 6 KB taken by every
   SuperType run, also a plain type); read between those two only, by the effect runs dmFlush calls */
static UBYTE *page;
static UWORD *pos;   /* FALLINGROWS: (row << 8) | column of each byte that draws a glyph, else 0xffff */
#endif
static WORD len, row, col, cols = 80, lim = MAXROWS - 1, esc, st[MAXROWS], en[MAXROWS];

static void layReset(void) { len = 0; row = 0; st[0] = en[0] = col; }

/* one byte into the layout; returns 1 when the page is full and must be printed */
static WORD lay(UBYTE c)
{
    pos[len] = 0xffff;
    page[len++] = c;
    if (esc) esc = !(c >= 0x40 && c <= 0x7e && c != '[');
    else if (c == 0x1b || c == 0x9b) esc = 1;
    else if (c == '\n') { row++; col = 0; st[row] = en[row] = 0; if (row >= lim) return 1; }
    else if (c == '\r') col = 0;
    else if (c == '\b') { if (col > 0) col--; }
    else if (c == '\t') { col = (col + 8) & ~7; if (col > cols) col = cols; if (col > en[row]) en[row] = col; }
    else if (c >= ' ' && c != 127) {
        /* wrap: the glyph goes on the next row like the console puts it, also on the page's last row (it ends the
           page there, so the next page starts at the column the console is at) */
        if (col >= cols) { row++; col = 0; st[row] = en[row] = 0; }
        if (col < 256) pos[len - 1] = (UWORD)(row << 8 | col);
        if (++col > en[row]) en[row] = col;
        if (row >= lim) return 1;
    }
    return len >= PAGE - 1;
}

/* the copper wait h for lores beam pixel px (display window left diw, lead from LEAD/LEAD13), rounded to the 8 hires
   step a wait resolves: up = the first step at or right of px, else the last step at or left of it */
static WORD beamH(WORD diw, WORD px, WORD lead, WORD up)
{
    WORD x = diw + px - lead;
    WORD h = ((x + (up ? 3 : 0)) >> 2) << 1;
    return h < 0 ? 0 : h > 0xe2 ? 0xe2 : h;
}

/* colour a + (b - a) * t / 256 per 4-bit channel, t 0..256, no divide */
static UWORD cmix(UWORD a, UWORD b, WORD t)
{
    UWORD r = 0;
    WORD s;
    for (s = 0; s <= 8; s += 4)
        r |= (UWORD)((((a >> s) & 15) * (256 - t) + ((b >> s) & 15) * t + 128) >> 8) << s;
    return r;
}

/* PRINTER on AGA, bank zones: BPLCON4's BPLAM byte is XORed into every pixel's colour number, so XI shows bank
   64.. (the screen's colours, pen = ink) and XH bank 32.. (pen = paper). A mid-line colour change needs a LOCT=0
   move that shows the 12-bit colour until the LOCT=1 half lands 2 moves (4 hires cells) later; the 12-bit paper
   0x112 is dark, and that seam showed as dark characters ahead of the head on every placement of the moves
   (owner AGA rig 33, W203-b). One BPLCON4 move per zone is exact and instant. The zones of one scanline from L to R
   with the ink in a..b, dir 1 right, -1 left, 0 a hidden row: h[k] the wait, v[k] BPLCON4; returns the count */
#define XI 0x40
#define XH 0x20
static WORD maskZones(WORD *h, UWORD *v, WORD dir, WORD L, WORD R, WORD a, WORD b, UWORD bc4)
{
    UWORD ink = bc4 ^ (XI << 8), hid = bc4 ^ (XH << 8), cur = bc4, z[4];
    WORD x[4], i, n = 0;
    x[0] = L; z[0] = dir > 0 ? bc4 : hid;
    x[1] = a; z[1] = dir ? ink : hid;
    x[2] = b; z[2] = dir > 0 ? hid : dir ? bc4 : hid;
    x[3] = R; z[3] = bc4;
    for (i = 0; i < 4; i++)
        if (z[i] != cur && (i == 3 || x[i] < x[i + 1])) { h[n] = x[i]; v[n++] = cur = z[i]; }
    return n;
}

/* BPLCON3 BANK2-0 (bits 15-13) for writes to colour registers x..x+31: bank = x / 32. 1 << 14 is bank 2, not 1:
   the pen = paper copy went to 64.. and the ink copy to 128.., so XH showed registers 32.. never loaded (the
   hidden rows' paper was not the shell's, owner AGA rig 33, W232) */
static UWORD bankBits(UWORD x) { return (UWORD)((x >> 5) << 13); }

/* SCANNER: the colours of a page line d beam lines above the beam (negative: below it), draft effects.js
   'scanner-beam' (its overlay colour 4 = background *bc, colour 5 = text *tc). 0: line untouched, the text shows;
   1: only the text pen changes (to bg: hidden); 2: background and text pen both change */
static WORD beamLine(WORD d, UWORD bg, UWORD fg, UWORD *bc, UWORD *tc)
{
    if (d > 40) return 0;
    if (d <= -8) { *tc = bg; return 1; }
    if (d < 0) { *bc = *tc = cmix(0x4c4, bg, -d * 32); return 2; }   /* glow ahead of the beam, text still hidden */
    if (d < 3) { *bc = 0xbfb; *tc = 0xfff; return 2; }                 /* the beam */
    *bc = cmix(cmix(0x8f8, bg, 154), bg, d >= 14 ? 256 : d * 18);      /* afterglow: 0.6 toward bg, gone in 14 lines */
    *tc = cmix(0xbfb, fg, (WORD)((d * 205) >> 5));                     /* phosphor fades to the text colour in 40 */
    return 2;
}

/* SCANNER on the overlay plane: overlay row r is page line y0 + r with the beam at line b4 / 4; sh 2, or 3 on
   interlace (d in beam lines, two page lines each, as beam()); line[r] the band's background, ink[r] the text pen, both the stock colours where beamLine leaves the line alone */
static void beamRows(WORD y0, WORD n, WORD b4, WORD sh, UWORD bg, UWORD fg, UWORD *line, UWORD *ink)
{
    WORD r;
    for (r = 0; r < n; r++) {
        line[r] = bg; ink[r] = fg;
        beamLine((WORD)((b4 - 4 * (y0 + r)) >> sh), bg, fg, &line[r], &ink[r]);
    }
}

#ifndef DM_HOST
static struct ConUnit *cu;
static struct Window *win;
static struct ViewPort *vp;
static struct UCopList *list, *prevIns;
static BPTR out;
static WORD (*waitf)(WORD);
extern WORD bplcon3(struct ViewPort *v);   /* supertype.c */
extern WORD sysReg(struct ViewPort *v, UWORD reg, WORD dflt);
static ULONG pal24[32];   /* PRINTER bank zones: the screen's colours, nb of them (0: zones off, cset path) */
static WORD nb;
static UWORD bc4;
static ULONG stock24, bg24;   /* REVEAL and PRINTER on AGA: the 24-bit text pen (bit 24 set: known) and background colours */
static WORD bc3;
static WORD on, fall, pen, bpen, hs, lace, diw, cursorOff, wl, wt, ww, wh, ycp, chip;
static WORD ovOn;   /* SCANNER holds the overlay plane (beamPlane) */
/* FALLINGROWS: the console cursor, counted here from the start and never read back after it (vtcon hands out a ROM
   unit whose cu_XCP and cu_YCP stay 0, 0, so the page step never came and old text was never cleared) */
static WORD cx, cy;
static UWORD stock, bg;

/* the display window's left edge in lores beam pixels, from the screen's copper list (Happy Cursor diwLeft) */
static WORD diwLeft(void)
{
    struct CopList *cl = vp->DspIns;
    struct CopIns *ci;
    WORD i;
    if (cl && (ci = cl->CopIns))
        for (i = 0; i < cl->Count; i++, ci++)
            if ((ci->OpCode & 3) == COPPER_MOVE && (ci->DESTADDR & 0x1fe) == 0x08e) return (WORD)(ci->DESTDATA & 0xff);
    return 0x81;
}

/* console column c on the beam, in colour clocks (2 lores pixels), as Happy Cursor's rainbow. A copper wait only
   resolves 2 colour clocks (4 lores pixels, 8 hires), so the move lands on a step: up = the first step at or right of
   the column's left pixel, else the last step at or left of it. The text area's left edge must round up: on 1.3 the
   text starts right after the 2 hires pixel left border (same pen), and the step left of it covered the border
   (owner rig 27: "left shell border cleared"). The price: up to 3 lores pixels of column 0 show before the head. */
static WORD hpos(WORD c, WORD up)
{
    return beamH(diw, (win->LeftEdge + cu->cu_XROrigin + c * cu->cu_XRSize + (up ? (1 << hs) - 1 : 0)) >> hs,
                 GfxBase->LibNode.lib_Version < 36 ? LEAD13 : LEAD, up);
}

/* the user copper list u on the screen in place of the current one (freed) */
static void setList(struct UCopList *u)
{
    struct UCopList *old = list;
    if (!old) prevIns = vp->UCopIns;
    Forbid(); vp->UCopIns = u; Permit();
    RethinkDisplay();
    if (old) { FreeCopList(old->FirstCopList); FreeMem(old, sizeof(*old)); }
    list = u;
}

static void dropList(void)
{
    if (ovOn) { ovStop(); ovOn = 0; }
    if (!list) return;
    Forbid(); vp->UCopIns = prevIns; Permit();
    RethinkDisplay();
    FreeCopList(list->FirstCopList);
    FreeMem(list, sizeof(*list));
    list = NULL;
}

/* the mask with the head on console row r at column hc, moving dir (1 right, -1 left): rows above r show, the
   part of row r the head has passed shows, everything below is the background colour down to the window bottom.
   Every change sits between the text area's left and right edge (L, R): outside them, the window borders and other
   windows on the scanline keep the stock colour (1.3 draws the borders in the text pen, owner saw them cleared).
   Colours go through cset: on AGA a 12-bit bg is not the paper (vtcon paper (26,27,38) -> 0x112), and the hidden
   page showed as dark text before the head (owner AGA rig 33, W203) */
static void cset(struct UCopList *u, UWORD reg, UWORD c);
static void mask(WORD r, WORD hc, WORD dir)
{
    struct UCopList *u;
    UWORD reg = (UWORD)(0x180 + 2 * pen);
    WORD ry = cu->cu_YRSize, y0 = win->TopEdge + cu->cu_YROrigin + r * ry, y;
    WORD bot = win->TopEdge + win->Height - win->BorderBottom - 1;
    WORD L = hpos(0, 1), R = hpos(cols, 0), Lw = L - (stock24 ? 8 : 0);   /* 4 moves: start early, as chipGen */
    WORD a = hpos(dir > 0 ? hc - INK : hc, 0), b = hpos(dir > 0 ? hc : hc + INK, 0);
    /* AGA, head moving right: a copper move takes 4 colour clocks, and cset's bg lands only with its 3rd move (the
       LOCT low half); the 1st already shows bg rounded to 12 bits (dark text). Waiting at b let the 12-bit bg and,
       behind the ink's own 4 moves, the ink run 8-12 colour clocks (4-6 hires cells) right of the head: dark
       characters ahead of the text (owner AGA rig 33, W207). So the ink is one move (12 bits: exact on AGA too)
       landing at a, and the bg's 4 moves start 16 colour clocks before b: the 12-bit step falls on the ink cells
       behind the head, the head's cell is hidden in the exact paper. KS 1.3 / OCS: one move each, waits unchanged */
    WORD ha = dir > 0 && stock24 ? 4 : 0, hb = dir > 0 && stock24 ? 16 : 0;
    if (a < L) a = L;
    if (b > R) b = R;
    if (bot < y0 || !(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) return;
    if (nb) {   /* AGA bank zones: banks loaded at the viewport's top, then only BPLCON4 moves (maskZones) */
        WORD h[4], k, n, bk, i;
        UWORD v[4], c3 = (UWORD)(bc3 & ~0xe200);
        ULONG c;
        UCopperListInit(u, 8 * (bot - y0 + 1) + 4 * nb + 10);
        CWAIT(u, 0, 0);
        for (bk = 1; bk <= 2; bk++) {   /* bk 1: XH bank, pen = paper; 2: XI bank, pen = ink */
            UWORD bs = bankBits(bk == 1 ? XH : XI);
            CMOVE(u, *(UWORD *)0xdff106, (UWORD)(c3 | bs));
            for (i = 0; i < nb; i++) {
                c = i == pen ? (bk == 1 ? bg24 : 0xff2222) : pal24[i];
                CMOVE(u, *(UWORD *)(0xdff180 + 2 * i), (UWORD)(((c >> 12) & 0xf00) | ((c >> 8) & 0xf0) | ((c >> 4) & 0xf)));
            }
            CMOVE(u, *(UWORD *)0xdff106, (UWORD)(c3 | bs | 0x200));
            for (i = 0; i < nb; i++) {
                c = i == pen ? (bk == 1 ? bg24 : 0xff2222) : pal24[i];
                CMOVE(u, *(UWORD *)(0xdff180 + 2 * i), (UWORD)(((c >> 8) & 0xf00) | ((c >> 4) & 0xf0) | (c & 0xf)));
            }
        }
        CMOVE(u, *(UWORD *)0xdff106, (UWORD)bc3);
        for (y = y0; y <= bot; y += 1 + lace) {
            n = y < y0 + ry ? maskZones(h, v, dir, L, R, a, b, bc4) : maskZones(h, v, 0, L, R, L, L, bc4);
            for (k = 0; k < n; k++) { CWAIT(u, waitRow(y, lace), h[k]); CMOVE(u, *(UWORD *)0xdff10c, v[k]); }
        }
        CEND(u);
        setList(u);
        return;
    }
    UCopperListInit(u, 20 * ry + 10 * (bot - y0 + 1) + 4);   /* a colour is up to 4 moves (cset, AGA) */
    /* beam line 255: graphics puts its wrap WAIT (255, 0xde) after this line's MOVEs. A wait past 0xde there (R in a
       tall window: W249, A500 rig 33) reaches that WAIT on line 256, where it never passes: the rest of the frame's
       list is lost and the lines below the window show garbage. So that one line's waits end by 0xd8 (as follower W225) */
    WORD wl = (WORD)(255 - GfxBase->ActiView->DyOffset - win->WScreen->ViewPort.DyOffset);
#define MW(h) ((y >> lace) == wl && (h) > 0xd8 ? 0xd8 : (h))
    for (y = y0; y < y0 + ry && y <= bot; y += 1 + lace) {   /* one copper line per beam line: a laced pair shares one */
        CWAIT(u, waitRow(y, lace), MW(Lw)); cset(u, reg, dir > 0 ? stock : bg);
        CWAIT(u, waitRow(y, lace), MW(a - ha)); CMOVE(u, *(UWORD *)(0xdff000 + reg), INKRGB);
        CWAIT(u, waitRow(y, lace), MW(b - hb)); cset(u, reg, dir > 0 ? bg : stock);
        CWAIT(u, waitRow(y, lace), MW(R)); cset(u, reg, stock);
    }
    for (; y <= bot; y += 1 + lace) {
        CWAIT(u, waitRow(y, lace), MW(Lw)); cset(u, reg, bg);
        CWAIT(u, waitRow(y, lace), MW(R)); cset(u, reg, stock);
    }
#undef MW
    CEND(u);
    setList(u);
}

/* SCANNER: the page lines y0..y1-1 with the beam at screen line b4 / 4. Below the beam the text pen is the background
   colour (the page is hidden), at and above it the draft's glow; 40 beam lines above, the text shows plainly. Changes
   sit between the text area's left and right edge, as mask() */
/* the window interior on the screen, x0..x1: inside BorderLeft/BorderRight; 1.3 draws each side border as a thin
   line at the outer edge, the rest of BorderLeft/Right stays background (rig 34 hires CON: band stopped 2 hires short
   left, 16 right), so there the interior runs up to the lines */
static void inner(WORD *x0, WORD *x1)
{
    *x0 = win->LeftEdge + win->BorderLeft; *x1 = win->LeftEdge + win->Width - win->BorderRight - 1;
    if (GfxBase->LibNode.lib_Version < 36) {
        WORD y = win->Height >> 1, x;
        for (x = 0; x < win->BorderLeft && ReadPixel(win->RPort, x, y) != 0; x++) ;
        *x0 = win->LeftEdge + x;
        for (x = win->Width - 1; x >= win->Width - win->BorderRight && ReadPixel(win->RPort, x, y) != 0; x--) ;
        *x1 = win->LeftEdge + x;
    }
}

static void beam(WORD y0, WORD y1, WORD b4)
{
    struct UCopList *u;
    UWORD *reg = (UWORD *)(0xdff180 + 2 * (pen & 31)), *breg = (UWORD *)(0xdff180 + 2 * (bpen & 31)), bc, tc;
    UWORD c3 = (UWORD)(bc3 & ~0xe200), bk = pen > 31 || bpen > 31;   /* bk: a pen past 31 (SCANNER on AGA, chipPens) */
    WORD L, R, y, k, x0, x1, lead = GfxBase->LibNode.lib_Version < 36 ? LEAD13 : LEAD;
    /* bounded by the interior, not the text columns (the columns end up to a glyph short of the right border); a wait
       resolves 4 lores px, so each side rounds inward: a gap of 0..3 lores px, never the band on the border */
    inner(&x0, &x1);
    L = beamH(diw, (x0 + (1 << hs) - 1) >> hs, lead, 1); R = beamH(diw, (x1 + 1) >> hs, lead, 0);
    if (!(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) return;
    UCopperListInit(u, 6 * (y1 - y0) + 10);
    /* a pen past 31: BPLCON3 bank bits pick its register group of 32. They steer writes only, never the display; the
       system's value goes back after the last line */
#define BANK(p) CMOVE(u, *(UWORD *)0xdff106, (UWORD)(c3 | bankBits(p)))
#define SIDE(h, t, b) do { CWAIT(u, waitRow(y, lace), h); CMOVE(u, *reg, t); if (k > 1) CMOVE(u, *breg, b); } while (0)
    /* pens past 31 mean 6 to 8 planes, whose fetch takes the copper's slots inside the display: the left wait woke
       up to 37 lores px late (owner laced 640x512x8: band cut off on the left, column 0 of the hidden rows showed).
       Such pens are vtcon's own, so their colours change for the whole line, at its start, before the fetch.
       shortcut: another window drawn in the same two pens gets the band too, bound it by a plane then */
    if (bk) {
        for (y = y0; y < y1; y += 1 + lace) {
            bc = bg;
            if (!beamLine((WORD)((b4 - 4 * y) >> (2 + lace)), bg, stock, &bc, &tc)) continue;   /* untouched lines lie above the touched ones only */
            CWAIT(u, waitRow(y, lace), 0); BANK(pen); CMOVE(u, *reg, tc); BANK(bpen); CMOVE(u, *breg, bc);
        }
        CWAIT(u, waitRow(y, lace), 0); BANK(pen); CMOVE(u, *reg, stock); BANK(bpen); CMOVE(u, *breg, bg);
        CMOVE(u, *(UWORD *)0xdff106, (UWORD)bc3);
    }
    else for (y = y0; y < y1; y += 1 + lace) {   /* one copper line per beam line, d in beam lines */
        if (!(k = beamLine((WORD)((b4 - 4 * y) >> (2 + lace)), bg, stock, &bc, &tc))) continue;
        SIDE(L, tc, bc);
        SIDE(R, stock, bg);
    }
#undef SIDE
#undef BANK
    CEND(u);
    setList(u);
}

/* SCANNER on the overlay plane (overlay.c, as RASTERBARS), set over the window interior on the page lines y0..y1-1:
   the band then ends on the exact pixel of the inner border edges, which beam()'s 8-hires copper steps cannot hit
   (owner A500 3.1: gaps between band and borders, the step left of the text also coloured the border's dark line).
   Interlace too: the mask is the same on every row (ovStartRows same).
   0 = no plane here (depth, fetch slot, plane taken, a pen past the overlay's colours): beam() instead */
#define BEAMMAX 300
static UWORD bLine[BEAMMAX], bInk[BEAMMAX], bPens[16];
static WORD beamPlane(WORD y0, WORD y1)
{
    struct Screen *scr = win->WScreen;
    struct BitMap *bm = scr->RastPort.BitMap;
    WORD x0, x1, ry, i;
    UBYTE *row;
    inner(&x0, &x1);
    if (y1 - y0 + 1 > BEAMMAX || x0 < 0 || x1 >= scr->Width || x1 < x0) return 0;
    ry = vp->RasInfo->RyOffset;
    if (!ovStartRows(vp, bm, y0 - ry, y1 - 1 - ry, 1)) return 0;
    if (pen >= (1 << ovDepth) || bpen >= (1 << ovDepth)) { ovStop(); return 0; }
    row = ovBuf;
    for (i = x0; i <= x1; i++) row[i >> 3] |= (UBYTE)(0x80 >> (i & 7));
    for (i = 1; i < ovRows; i++) CopyMem(row, ovBuf + (LONG)i * ovBpr, ovBpr);
    for (i = 0; i < (1 << ovDepth); i++) bPens[i] = (UWORD)GetRGB4(vp->ColorMap, i);
    return ovOn = 1;
}

static void beamOv(WORD b4)
{
    beamRows((WORD)(ovTop + vp->RasInfo->RyOffset), ovRows, b4, 2 + lace, bg, stock, bLine, bInk);   /* ovTop: interlace may start a row above y0 */
    ovLines(bLine, bPens, bInk, pen, bpen);
}

/* a moved or resized window: the chipset styles stop on it (the cursor line is no test there, vtcon keeps it 0) */
static WORD moved(void)
{
    return win->LeftEdge != wl || win->TopEdge != wt || win->Width != ww || win->Height != wh;
}

/* plan 5.5: a moved or resized window, or other output scrolling it, ends the effect */
static WORD gone(void)
{
    return moved() || cu->cu_YCP != ycp;
}

static void say(const char *s, LONG n) { Write(out, (APTR)s, n); }

/* CSI n f, n below 1000, without a divide (no C library) */
static void csi(WORD n, UBYTE f)
{
    UBYTE b[6];
    WORD i = 0, d, k, lead = 0;
    static const WORD p10[] = { 100, 10, 1 };
    b[i++] = 0x9b;
    for (k = 0; k < 3; k++) {
        for (d = 0; n >= p10[k]; d++) n -= p10[k];
        if (d || lead || k == 2) { b[i++] = (UBYTE)('0' + d); lead = 1; }
    }
    b[i++] = f;
    say((const char *)b, i);
}

/* the console's cursor off (1) or back on (0): CSI 0 SP p / CSI SP p (SCR, set cursor rendering) */
void conCursor(BPTR o, WORD off) { Write(o, (APTR)(off ? "\x9b" "0 p" : "\x9b" " p"), off ? 4 : 3); }

static void cursor(WORD off)
{
    if (off == cursorOff) return;
    conCursor(out, off);
    cursorOff = off;
}

/* the pen method: a text pen the copper can reach on a planar screen. GetBitMapAttr is V39: a 1.3 machine has
   only planar screens */
WORD dmChip(struct ConUnit *u)
{
    WORD p = u->cu_FgPen, b = u->cu_BgPen;
    return (WORD)(!(p < 1 || p > 31 || p == b || b > 31)
        && !(GfxBase->LibNode.lib_Version >= 39 && !(GetBitMapAttr(u->cu_Window->WScreen->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD)));
}

/* the colours of pen and bpen: 12 bits, and for REVEAL on AGA 24 */
static void penColours(void)
{
    stock = (UWORD)GetRGB4(vp->ColorMap, pen);
    bg = (UWORD)GetRGB4(vp->ColorMap, bpen);
    stock24 = bg24 = 0;
    nb = 0;
    if ((fall == 7 || fall == 0) && GfxBase->LibNode.lib_Version >= 39 && (GfxBase->ChipRevBits0 & GFXF_AA_ALICE)) {
        ULONG t[3];
        GetRGB32(vp->ColorMap, pen, 1, t); stock24 = ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24) | 0x1000000;
        GetRGB32(vp->ColorMap, bpen, 1, t); bg24 = ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24);
        bc3 = bplcon3(vp);
        /* PRINTER: bank zones when the XOR stays inside 64 + 32 registers (depth up to 5, BPLAM unused) */
        nb = 0;
        if (fall == 0) {
            WORD d = (WORD)GetBitMapAttr(win->WScreen->RastPort.BitMap, BMA_DEPTH), i;
            bc4 = (UWORD)sysReg(vp, 0x10c, 0x0011);
            if (d <= 5 && pen < (1 << d) && bpen < (1 << d) && !(bc4 & 0xff00)) {
                for (i = 0; i < (1 << d); i++) {
                    GetRGB32(vp->ColorMap, i, 1, t);
                    pal24[i] = ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24);
                }
                nb = 1 << d;
            }
        }
    }
}

WORD dmStart(struct ConUnit *u, BPTR o, WORD (*w)(WORD), WORD mode, WORD tp)
{
    struct Screen *scr;
    cu = u; out = o; waitf = w; fall = mode;
    win = cu->cu_Window; scr = win->WScreen; vp = &scr->ViewPort;
    pen = cu->cu_FgPen; bpen = cu->cu_BgPen;
    chip = dmChip(u);
    /* the pens the console really draws with, measured before the clear (supertype.c prePen, tp): vtcon keeps
       cu_FgPen/cu_BgPen at 1/0 while it draws in pens of its own, so BARRELROLL, WOBBLE and VECTOR drew the
       overlay in pen 1's near-black (W236, AGA rig 33). Nothing measured (tp < 1, ROM console): the unit's pens */
    if (tp > 0 && rfPaper >= 0 && tp != rfPaper && ((tp < 32 && rfPaper < 32) || scr->RastPort.BitMap->Depth > 4)) { pen = tp; bpen = rfPaper; }
    /* REVEAL writes glyphs through the console only: any pen, any screen (its chipset styles ask chip) */
    if (mode != 7 && !chip) return 0;
    if (!pos && !(pos = AllocMem(3L * PAGE, MEMF_PUBLIC))) return 0;   /* the text then types plainly */
    page = (UBYTE *)(pos + PAGE);
    penColours();
    hs = (vp->Modes & SUPERHIRES) ? 2 : (vp->Modes & HIRES) ? 1 : 0;
    lace = (vp->Modes & LACE) ? 1 : 0;
    diw = diwLeft();
    cols = cu->cu_XMax + 1;
    lim = cu->cu_YMax - 1 < MAXROWS - 1 ? cu->cu_YMax - 1 : MAXROWS - 1;   /* a page fits below one row of old text */
    if (mode == 5) { cursor(1); shOut(cu, out, bpen, stock, waitf); }   /* SHATTER: old text away, console cleared */
    if (mode == 6 && lim > 2) lim = 2;   /* VECTOR: the head is the title and the first line */
    col = cx = cu->cu_XCP; cy = cu->cu_YCP;
    layReset();
    on = 1;
    return 1;
}

/* write the page plainly, no effect */
static void plainPage(void)
{
    if (len) say((const char *)page, len);
    cy += row; if (cy > cu->cu_YMax) cy = cu->cu_YMax;   /* shortcut: CSI moves in the page are not counted */
    cx = col;
    layReset();
}
static void landPage(void) { say((const char *)page, len); }
static void clearWin(void) { say(ST_CLS, sizeof(ST_CLS) - 1); }

/* chipset REVEAL (reveal.h RV_CHIP): the copper list for frame f of copper style k over the page's H beam lines from
   screen line y0, the shown text at fade level a (0..256 as rvChip's t, 0 hides; FADE is its own fade); k < 0 gives
   every line fade level a. A line gets the text pen's colour at the text area's left edge, the
   colour of its other part at the split rvChip names, and the stock colour back at the right edge, as mask();
   a line that shows plainly gets no moves.
   shortcut: only the console's text pen is masked, as PRINTER and SCANNER do: text in other pens shows when the
   page lands. Mask more pens here if a multi-colour text needs it */

/* the list is built once per page and then poked in place each frame, as supertype.c rbCopper (copperletters.c's
   method): a RethinkDisplay per frame rebuilt the whole display, and the first one, which grows the merged list,
   blinked the screen once before every run (owner, AGA rig); during a window resize it also fought Intuition for
   its lock every frame (SHUTTER froze the machine). So every line has the same instructions in every frame (3 waits,
   3 colours), a shown line just sets the stock colour. Build: pk = 0. Poke: pk = 1, the same sequence is written
   into the user CopIns (a foreign RethinkDisplay keeps it) and after the mark into the merged hardware lists
   (ph[0] LOF, ph[1] SHF); anything that does not match sets pbad and the caller rebuilds */
#define CHIP_MARK 0x5352
static UBYTE pk, pbad;
static struct CopIns *pui;
static WORD puin, phn[2], pvo[2], sigY0, sigH;
static UWORD *ph[2];

static void pmove(struct UCopList *u, UWORD reg, UWORD val)
{
    WORD l;
    if (!pk) { CMOVE(u, *(UWORD *)(0xdff000 + reg), val); return; }
    if (puin <= 0 || (pui->OpCode & 3) != COPPER_MOVE || (pui->DESTADDR & 0x1fe) != reg) { pbad = 1; return; }
    pui->DESTDATA = val; pui++; puin--;
    for (l = 0; l < 2; l++) if (ph[l]) {
        while (phn[l] > 0 && ((ph[l][0] & 1) || (ph[l][0] & 0x1fe) != reg)) { ph[l] += 2; phn[l]--; }
        if (phn[l] <= 0) { pbad = 1; return; }
        ph[l][1] = val; ph[l] += 2; phn[l]--;
    }
}

/* a wait: in the hardware list the next wait on the same beam line (pvo: the list's line offset), so a wait MrgCop
   adds for line 255 is skipped; only the horizontal position changes from frame to frame */
static void pwait(struct UCopList *u, WORD v, WORD h)
{
    WORD l;
    if (!pk) { CWAIT(u, v, h); return; }
    if (puin <= 0 || (pui->OpCode & 3) != COPPER_WAIT || pui->VWAITPOS != v) { pbad = 1; return; }
    pui->HWAITPOS = h; pui++; puin--;
    for (l = 0; l < 2; l++) if (ph[l]) {
        while (phn[l] > 0 && (!(ph[l][0] & 1) || (ph[l][1] & 1) || (UBYTE)(ph[l][0] >> 8) != (UBYTE)(v + pvo[l]))) { ph[l] += 2; phn[l]--; }
        if (phn[l] <= 0) { pbad = 1; return; }
        ph[l][0] = (UWORD)((ph[l][0] & 0xff01) | (h & 0xfe)); ph[l] += 2; phn[l]--;
    }
}

/* one colour move. On AGA a 12-bit move sets both nibbles of each gun, so the text pen's own colour and the
   background (the hidden state) go as two halves through BPLCON3 LOCT, or the pen would not match its stock colour
   and hidden text would show faintly. Colours between them only exist for a frame: 12 bits, both halves the same
   (always four moves on AGA, so every frame has the same instructions) */
static void cset(struct UCopList *u, UWORD reg, UWORD c)
{
    ULONG v;
    UWORD hi = c, lo = c;
    if (!stock24) { pmove(u, reg, c); return; }
    if (c == stock || c == bg) {
        v = c == stock ? stock24 : bg24;
        hi = (UWORD)(((v >> 12) & 0xf00) | ((v >> 8) & 0xf0) | ((v >> 4) & 0xf));
        lo = (UWORD)(((v >> 8) & 0xf00) | ((v >> 4) & 0xf0) | (v & 0xf));
    }
    pmove(u, reg, hi);
    pmove(u, 0x106, (UWORD)(bc3 | 0x200));
    pmove(u, reg, lo);
    pmove(u, 0x106, (UWORD)bc3);
}

/* every chipset REVEAL's curve, frame g of 64 (SLIDE's ease): 256 - 256 * ((64 - g) / 64)^3, a cubic ease-out to 256 */
static WORD ease(WORD g)
{
    UWORD q = 64 - g;
    return 256 - (WORD)(((ULONG)(UWORD)(q * q) * q) >> 10);
}

static void chipGen(struct UCopList *u, WORD k, WORD f, WORD a, WORD y0, WORD H)
{
    UWORD reg = (UWORD)(0x180 + 2 * pen), c, lc, rc, c1, c2;
    WORD L = hpos(0, 1), R = hpos(cols, 0), ry = cu->cu_YRSize >> lace, y, yr = 0, r = 0, t, x, h, v, hm;
    for (y = 0; y < H && !pbad; y++) {
        t = a; x = 256;
        if (k >= 0) {
            t = rvChip(k, f, y, yr, r, H, &x);
            if (k && t <= 256) t = (WORD)(((ULONG)(UWORD)t * (UWORD)a) >> 8);   /* the wipe's shown part fades in */
        }
        if (++yr >= ry) { yr = 0; r++; }
        v = (y0 >> lace) + y;
        if (t == 256 && (x == 256 || x == -256)) { c1 = c2 = stock; hm = R; }   /* shown: the stock colour */
        else {
            c = t > 256 ? 0xfff : cmix(bg, stock, t);
            lc = x > 0 ? c : bg; rc = x < 0 ? c : bg;
            h = (L + (WORD)(((ULONG)(UWORD)(R - L) * (UWORD)(x < 0 ? 256 + x : x)) >> 8)) & ~1;
            c1 = h > L ? lc : rc;
            if (h > L && h < R) { hm = h; c2 = rc; } else { hm = R; c2 = c1; }
        }
        /* AGA: the two halves of a 24-bit colour take 8 colour clocks, so they start that far left of the text.
           shortcut: text-pen pixels in the 4 columns left of the console flicker hidden, move the lead if a
           neighbour window shows it */
        pwait(u, v, L - (stock24 ? 8 : 0));
        if (!y) pmove(u, 0x1fe, CHIP_MARK);
        cset(u, reg, c1);
        pwait(u, v, hm); cset(u, reg, c2);
        pwait(u, v, R); cset(u, reg, stock);
    }
}

/* the merged hardware list from the mark on (the wait before it is the list's first), NULL without it */
static UWORD *chipMark(struct cprlist *hl, WORD *n, WORD *vo, WORD v0)
{
    UWORD *w;
    WORD i;
    if (!hl) return NULL;
    for (i = 0, w = hl->start; i < hl->MaxCount && w[0] != 0xffff; i++, w += 2)
        if (i && !(w[0] & 1) && (w[0] & 0x1fe) == 0x1fe && w[1] == CHIP_MARK && (w[-2] & 1)) {
            *vo = (WORD)((w[-2] >> 8) - v0); w -= 2; *n = hl->MaxCount - i + 1; return w;
        }
    return NULL;
}

/* frame f of style k: pokes when the list on the screen is this page's, else a new list and one RethinkDisplay */
static void chipList(WORD k, WORD f, WORD a, WORD y0, WORD H)
{
    struct UCopList *u;
    struct View *av = GfxBase->ActiView;
    WORD v0 = y0 >> lace;
    if (list && vp->UCopIns == list && y0 == sigY0 && H == sigH && av) {
        Forbid();
        pui = list->FirstCopList->CopIns; puin = list->FirstCopList->Count;
        ph[0] = chipMark(av->LOFCprList, &phn[0], &pvo[0], v0);
        ph[1] = lace ? chipMark(av->SHFCprList, &phn[1], &pvo[1], v0) : NULL;
        pbad = !ph[0] || (lace && !ph[1]);
        pk = 1;
        if (!pbad) chipGen(list, k, f, a, y0, H);
        pk = 0;
        Permit();
        if (!pbad) return;
    }
    if (!(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) return;
    if (!UCopperListInit(u, 15 * H + 4)) { FreeMem(u, sizeof(*u)); return; }   /* 3 waits and 3 four-move colours a line */
    pbad = 0;
    chipGen(u, k, f, a, y0, H);
    CEND(u);
    sigY0 = y0; sigH = H;
    setList(u);
}
extern WORD rnd(WORD n);   /* supertype.c */

/* the pens the console really draws with, measured from the window's pixels (rfProbe): vtcon keeps cu_FgPen and
   cu_BgPen at 1 and 0 and draws text and paper in pens of its own, so a mask on cu_FgPen's register changed a
   colour no pixel had and every copper style showed the page at once (owner rig 5). A window with no text yet
   gets one glyph for the measure, wiped again. Nothing measured (deep or blank screen): the unit's pens stay */
static void chipPens(void)
{
    WORD p = rfProbe(cu), i;
    if (p < 0 && st[0] < cu->cu_XMax) {
        say("#", 1);
        for (i = 0; i < 5 && (p = rfProbe(cu)) < 0; i++) WaitTOF();
        say("\b \b", 3);
        WaitTOF();   /* wiped before the blitter styles save the empty rows */
    }
    /* SCANNER on AGA takes pens past 31 too: vtcon draws an 8-plane screen in pens of its own high up (text 223), so
       kept at 1/0 the beam coloured registers no pixel used and the page showed as plain typing (owner laced 640x512x8).
       beam() selects the BPLCON3 bank for them; PRINTER and REVEAL write only registers 0..31, so they keep the limit */
    i = fall == 2 && GfxBase->LibNode.lib_Version >= 39 && (GfxBase->ChipRevBits0 & GFXF_AA_ALICE) ? 255 : 31;
    if (p < 0 || p > i || rfPaper < 0 || rfPaper > i) return;
    pen = p; bpen = rfPaper;
    penColours();
    if (pen > 31 || bpen > 31) bc3 = bplcon3(vp);
}

/* chipset REVEAL style k for the page of R rows at console row r0. The copper hides the page's lines, the page
   lands through the console (so the console ends as plain output leaves it), then the hardware shows it: the
   copper styles by a new list each frame, as SCANNER; the blitter styles (RV_BLIT on) copy the hidden page off
   the window, put the empty rows saved before the landing back, drop the mask and blit the text in.
   A moved or resized window ends the effect at once (the page is already landed).
   shortcut: a window scrolled or covered while a page appears shows that page misplaced until the effect ends.
   shortcut: the blitter styles read the window two frames after the landing write returns. A console that draws
   later than that gives an empty copy (the page then appears at once at the end); wait longer here if seen */
static void chipRun(WORD k, WORD r0, WORD R)
{
    struct RastPort *wr = win->RPort, rp;
    struct BitMap *bm[2] = { NULL, NULL };
    WORD ry = cu->cu_YRSize, x0 = cu->cu_XROrigin, yw = cu->cu_YROrigin + r0 * ry, W = cols * cu->cu_XRSize;
    WORD Hp = R * ry, y0 = win->TopEdge + yw, H = Hp >> lace, f, n, i, m, per, cnt = 0, off, st, tw, nx, tgt;
    if (k >= RV_BLIT && GfxBase->LibNode.lib_Version < 39) k = 0;   /* AllocBitMap is V39: FADE instead */
    if (k >= RV_BLIT) {
        ULONG d = GetBitMapAttr(wr->BitMap, BMA_DEPTH);
        bm[0] = AllocBitMap(W, Hp, d, 0, wr->BitMap); bm[1] = AllocBitMap(W, Hp, d, 0, wr->BitMap);
        if (!bm[0] || !bm[1]) { if (bm[0]) FreeBitMap(bm[0]); if (bm[1]) FreeBitMap(bm[1]); bm[0] = bm[1] = NULL; k = 0; }
    }
    chipPens();
    InitRastPort(&rp);
    if (bm[0]) { rp.BitMap = bm[0]; ClipBlit(wr, x0, yw, &rp, 0, 0, W, Hp, 0xc0); }
    chipList(-1, 0, 0, y0, H);
    WaitTOF();   /* the mask is on the screen before the page */
    landPage();
    if (!bm[0]) {
        n = rvChipFrames(k, H, ry >> lace);   /* the style's own frames, run on the eased curve in 64 */
        for (f = 1; f <= 64 && !waitf(1) && !moved(); f++) { m = ease(f); chipList(k, (WORD)(((ULONG)(UWORD)n * (UWORD)m) >> 8), m, y0, H); }
        dropList();
        return;
    }
    WaitTOF(); WaitTOF();
    rp.BitMap = bm[1]; ClipBlit(wr, x0, yw, &rp, 0, 0, W, Hp, 0xc0);
    BltBitMapRastPort(bm[0], 0, 0, wr, x0, yw, W, Hp, 0xc0);
    WaitBlit();
    /* the mask stays: the blitter styles fade the pen in on the eased curve as the text comes in */
    if (k == RV_BLIT) {   /* SLIDE: even rows come in from the right edge, odd rows from the left, one step a frame
           for 64 frames: off = W * (256 - ease) / 256 */
        for (f = 1; f < 64 && !waitf(1) && !moved(); f++) {
            m = ease(f);
            off = (WORD)(((ULONG)(UWORD)W * (UWORD)(256 - m)) >> 8);
            if (off <= 0) break;
            chipList(-1, 0, m, y0, H);
            for (i = 0; i < R; i++)
                BltBitMapRastPort(bm[1], (i & 1) ? off : 0, i * ry, wr, x0 + ((i & 1) ? 0 : off), yw + i * ry, W - off, ry, 0xc0);
        }
    } else {   /* TILES: 4 columns by 1 row each; i = 5i + 1 mod a power of two visits every tile once; by frame f
           of 64 n * ease(f) / 256 tiles are down */
        tw = 4 * cu->cu_XRSize; nx = (cols + 3) >> 2; n = nx * R;
        for (m = 1; m < n; m <<= 1) ;
        i = rnd(m); per = 0;
        for (f = 1; f <= 64 && !waitf(1) && !moved(); f++) {
            tgt = ease(f);
            chipList(-1, 0, tgt, y0, H);
            for (tgt = (WORD)(((ULONG)(UWORD)n * (UWORD)tgt) >> 8); cnt < tgt && per < m; per++) {
                i = (5 * i + 1) & (m - 1);
                if (i >= n) continue;
                for (off = 0, st = i; st >= nx; st -= nx) off += ry;   /* st, off: the tile's column and its row's line (no divide in this link) */
                st *= tw;
                BltBitMapRastPort(bm[1], st, off, wr, x0 + st, yw + off, st + tw > W ? W - st : tw, ry, 0xc0);
                cnt++;
            }
        }
    }
    BltBitMapRastPort(bm[1], 0, 0, wr, x0, yw, W, Hp, 0xc0);   /* the whole page, also after a stop */
    WaitBlit();
    dropList();   /* the stock pen colour back, also after a stop */
    FreeBitMap(bm[0]); FreeBitMap(bm[1]);
}

void dmFlush(void)
{
    WORD R = row + 1, r0, r, i, hc, dir = 1, y0, y1, sl = 1 + lace, b4 = 0, stop = 0;
    UBYTE nlc = '\n';
    if (!len) return;
    if (!on || R > cu->cu_YMax || (fall == 1 ? cx : cu->cu_XCP) != st[0]) { plainPage(); return; }
    if (fall == 1 && rfPaged(cy, R, cu->cu_YMax)) {   /* FALLINGROWS page step: old rows fall out first */
        cursor(1);
        stop = rfOut(cu, stock, waitf, clearWin);
        cx = cy = 0;   /* the clear homes the cursor */
        if (stop) { plainPage(); return; }   /* stopped: the rest plainly */
        if (st[0]) csi(st[0], 'C');
        cx = st[0];
    }
    if (R > 1) {   /* room for the page: it must not scroll while masked */
        for (i = 0; i < R - 1; i++) say((const char *)&nlc, 1);
        csi(R - 1, 'A');
        if (st[0]) csi(st[0], 'C');
    }
    r0 = fall == 1 ? cy : cu->cu_YCP;   /* FALLINGROWS: the room-making did not scroll (no page step needed) */
    if (r0 + R - 1 > cu->cu_YMax || (fall == 1 ? cx : cu->cu_XCP) != st[0]) { plainPage(); return; }
    wl = win->LeftEdge; wt = win->TopEdge; ww = win->Width; wh = win->Height; ycp = r0 + R - 1;
    y0 = wt + cu->cu_YROrigin + r0 * cu->cu_YRSize; y1 = y0 + R * cu->cu_YRSize;
    cursor(1);
    if (fall == 1 || fall == 6) {
        (fall == 1 ? rfRun : vtRun)(cu, page, pos, len, r0, R, stock, waitf, landPage);
        cy = r0 + R - 1; cx = col;   /* where the page left the cursor */
        layReset(); return;
    }
    if (fall == 7) {   /* REVEAL (reveal.c). A page that starts past the last column cannot be addressed: plainly */
        if (st[0] > cu->cu_XMax) { cursor(0); plainPage(); return; }
        /* the chipset styles need the pen method and a free copper; without them rvRun shows the page at once */
        if (rvStyle >= RV_CHIP && chip && !vp->UCopIns) chipRun(rvStyle - RV_CHIP, r0, R);
        else rvRun(page, pos, len, st[0], R, cu->cu_XMax, say, waitf, landPage);
        layReset(); return;
    }
    if (fall == 3) { brRun(cu, page, pos, len, r0, R, stock, bg, bpen, waitf, landPage); layReset(); return; }
    if (fall == 4) { wbRun(cu, page, pos, len, r0, R, stock, waitf, landPage); layReset(); return; }
    if (fall == 5) { shIn(cu, page, pos, len, r0, R, stock, waitf, landPage); layReset(); return; }
    chipPens();   /* PRINTER, SCANNER: the pens vtcon really draws with, as REVEAL's chipset styles */
    b4 = 4 * (y0 - 2 * sl);
    if (fall && beamPlane(y0, y1)) beamOv(b4); else if (fall) beam(y0, y1, b4); else mask(r0, st[0], 1);
    WaitTOF(); WaitTOF();   /* the mask is on the screen before the first glyph */
    say((const char *)page, len);
    /* the console must have put the page where the layout says, else no mask: the text just shows */
    if (!(list || ovOn) || cu->cu_YCP != r0 + R - 1 || cu->cu_XCP != col) stop = 1;
    if (fall) for (fxSync(), r = 0; !stop && b4 < 4 * (y1 + 44 * sl); r = fxNext(r, 1, 3000), b4 = 4 * (y0 - 2 * sl) + 5 * sl * r) {   /* 1.25 beam lines a frame, as the draft */
        if (ovOn) beamOv(b4); else beam(y0, y1, b4);
        stop = waitf(1) || gone();
    }
    else for (r = 0; r < R && !stop; r++) {
        WORD a = st[r], z = en[r];
        if (z <= a) continue;
        for (hc = dir > 0 ? a : z; !stop; hc += STEP * dir) {
            if (dir > 0 ? hc > z + INK : hc < a - INK) break;
            mask(r0 + r, hc, dir);
            stop = waitf(1) || gone();
        }
        dir = -dir;
    }
    dropList();
    layReset();
}

/* 0 once VECTOR has shown its head: the rest of the text types normally */
WORD dmPut(UBYTE c) { if (lay(c)) { dmFlush(); if (fall == 6) dmStop(1); } return on; }

void dmStop(WORD drop)
{
    if (!on) return;
    if (drop) layReset(); else dmFlush();
    dropList();
    cursor(0);
    FreeMem(pos, 3L * PAGE); pos = NULL; page = NULL;
    on = 0;
}
#endif
