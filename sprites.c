/* sprites.c -- Sprite Carriers (CARRIERS/S), plan F20 and "Carry" family.
 *
 * Seven hardware sprites (1 to 7: the mouse pointer keeps sprite 0) each carry one enlarged letter of the console
 * font along an arc and drop it into its cell; the console character is written on touchdown, so the text is real
 * console text the moment the carrier is gone. A new carrier leaves every GAP frames and flies DUR frames, so they
 * land in text order and every landing is simply the next byte written at the cursor. No bitplane is touched.
 *
 * The glyph is the console font's own bitmap, one sprite line per font line doubled (one per line on a laced
 * screen, where a sprite line is two screen lines), so it is twice the cell's height; sprite pixels are low
 * resolution, so on a high resolution screen it is also twice as wide. Over the last SHRINK frames it shrinks to
 * the cell's height (scHeight, scLines), so the frame on the cell matches the text that replaces it; a carrier lands
 * only after that frame was shown whole, however far the time credit ran the steps ahead.
 * With the rainbow on AGA the band's BPLCON3 sets the sprite resolution to the screen's (scBplcon3), so on a high
 * resolution screen a sprite pixel is a text pixel and the glyph is the text's width (ps 0); the mouse pointer is
 * that resolution too inside the band. OCS/ECS, and AGA without the rainbow, keep lores sprite pixels (2x wide).
 * Both sprite planes carry the glyph: colour 3
 * of each pair, registers 19, 23, 27, 31. With the rainbow (COLOUR=RAINBOW, graphics 39, planar, pen 1..31)
 * supertype.c's rainbow copper list (rbCopper) owns those four too: on every scanline they get the same colour as
 * the text pen, so a carrier lands in exactly its row's rainbow colour. Without it a user copper list here sets them
 * to the pen's colour inside the window and puts the stock values back below it; removing the list gives the
 * colours back, the ColorMap is never written. Sprites are not clipped by windows: scClip blanks every glyph pixel
 * outside the window's inner box each frame, so carriers fly in from beyond the edges and arc over the top row. The console cursor is off for the whole run (conCursor, dotmatrix.c).
 *
 * Bytes that are not glyphs (controls, escape sequences, a byte that would wrap the line) land every carrier first,
 * then go out at once; the cursor is counted here (scMove), never read back from the console. Ctrl-C and Ctrl-D (wait returns nonzero) write
 * every queued byte at once and end the effect; supertype.c prints the rest plainly.
 *
 * Only V33 (Kickstart 1.3) graphics calls: GetSprite, ChangeSprite, MoveSprite, FreeSprite, UCopperListInit,
 * CWAIT/CMOVE, FreeCopList, RethinkDisplay, GetRGB4.
 * MoveSprite takes screen coordinates (the KS 1.3 ROM halves x on high resolution, y on laced); scEdge keeps the
 *   left and top clamp clear of its truncation and of the one-pixel-left sprite offset (graphics autodoc, BUGS).
 * shortcut: on AGA the 12-bit moves round a 24-bit stock colour below the window; add LOCT moves if seen.
 */
#ifndef SC_HOST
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
#include <graphics/sprite.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "sprites.h"
#include "dotmatrix.h"
#include "rowfall.h"
#endif

#define DUR 26    /* frames a carrier flies (draft: 26) */
#define GAP 4     /* frames between two launches (draft: 4): DUR / GAP carriers in flight, at most NSPR */
#define NSPR 7
#define QN 32     /* queued bytes: carriers in flight plus the spaces between them */

/* 256 * (1 - (1 - t/DUR)^2) and 30 * sin(pi t/DUR): the draft's ease-out and arc, no floating point on a 68000 */
static const WORD ease[DUR + 1] = { 0, 19, 38, 56, 73, 89, 105, 119, 133, 147, 159, 171, 182, 192, 201, 210, 218,
                                    225, 232, 237, 242, 247, 250, 253, 254, 256, 256 };
static const WORD arc[DUR + 1] = { 0, 4, 7, 11, 14, 17, 20, 22, 25, 27, 28, 29, 30, 30, 30, 29, 28, 27, 25, 22, 20,
                                   17, 14, 11, 7, 4, 0 };

/* where a carrier's top left corner is at frame t (0..DUR) of a flight from (sx, sy) to (tx, ty): eased and lifted
   by the arc. Never clamped: a clamp to the window's box kept the first row and column short of their cells (rig 32:
   'S' due at 0,24 flew to the box corner 6,28) and squashed the arc under the top edge; scClip cuts what is outside */
static void scPath(WORD sx, WORD sy, WORD tx, WORD ty, WORD t, WORD *x, WORD *y)
{
    WORD dx = tx - sx, dy = ty - sy, e = ease[t];
    *x = sx + (WORD)((dx * e) >> 8);
    *y = sy + (WORD)((dy * e) >> 8) - arc[t];
}

/* sprites are not clipped by windows, so a carrier at x, y shows only its part inside the window's inner box: from
   x0, y0 (scEdge) to the right edge r and the bottom edge b (screen pixels, exclusive). Sprite pixel p covers 2^hs
   screen pixels, sprite line j 2^lace screen lines. Out: the first visible glyph column ox and line oy, how many
   columns nc and lines nl show (0 or less: nothing), and where the sprite goes, nx, ny: on the first visible pixel,
   never above or left of the box, so the hardware start stays on the screen */
static void scClip(WORD x, WORD y, WORD x0, WORD y0, WORD r, WORD b, WORD hs, WORD lace, WORD rows,
                   WORD *ox, WORD *oy, WORD *nc, WORD *nl, WORD *nx, WORD *ny)
{
    WORD m = 1 << hs, lp = 1 << lace, w = r > x ? (r - x) >> hs : 0, h = b > y ? (b - y) >> lace : 0;
    *ox = x < x0 ? (x0 - x + m - 1) >> hs : 0;
    *oy = y < y0 ? (y0 - y + lp - 1) >> lace : 0;
    *nc = (w < 16 ? w : 16) - *ox;
    *nl = (h < rows ? h : rows) - *oy;
    *nx = x + (*ox << hs);
    *ny = y + (*oy << lace);
}

/* the lowest x and y a carrier's top left corner may take so that no sprite pixel lands left of l or above t (the
   window's inner edge, screen pixels). MoveSprite (KS 1.3 ROM, and as documented since) halves x on a high resolution
   screen and y on a laced one, dropping the low bit, and simple sprites show one sprite pixel (2^hs screen pixels)
   left of the asked place: round up past the truncation, then add that pixel. */
/* the rainbow band's BPLCON3 from the screen's own as loaded: bank and LOCT cleared; with carriers on a high
   resolution screen (hs 1, 2) the sprite resolution (SPRES, bits 7:6) is the screen's: 10 hires, 11 super hires */
UWORD scBplcon3(UWORD screen, WORD hs) { return (UWORD)((screen & ~0xe2c0) | (hs ? (hs + 1) << 6 : screen & 0xc0)); }

static void scEdge(WORD l, WORD t, WORD hs, WORD lace, WORD *x0, WORD *y0)
{
    WORD m = 1 << hs;
    *x0 = ((l + m - 1) & -m) + m;
    *y0 = (t + lace) & -(1 << lace);
}

/* where the console's cursor is after c was written at col, row. The cursor is counted here from the home position
   the clear leaves and never read back: a console handler may hand out a unit it does not write through (vtcon
   answers ACTION_DISK_INFO with a ROM unit whose cu_XCP and cu_YCP stay 0, 0), and every read back then sent the
   carriers to row 0, column 0. A newline (CR and LF on a CON: window) and a glyph on the column past the last (the
   console wraps it) start the next row, which stays the last row while the console scrolls.
   shortcut: escape sequences and the other controls are taken not to move the cursor, follow CSI cursor moves here
   if a text with them is typed. */
void scMove(UBYTE c, WORD cols, WORD ymax, WORD *col, WORD *row)
{
    if (c == '\f') *col = *row = 0;
    else if (c == '\r') *col = 0;
    else if (c == '\b') { if (*col) --*col; }
    else if (c == '\t') { *col = (*col | 7) + 1; if (*col >= cols) *col = cols - 1; }
    else if (c == '\n' || (c >= ' ' && c != 127 && !(c >= 0x80 && c < 0xa0) && *col >= cols)) {
        *col = c != '\n';
        if (*row < ymax) ++*row;
    } else if (c >= ' ' && c != 127 && !(c >= 0x80 && c < 0xa0)) ++*col;   /* a glyph: put() passes every byte (RTG skip cell) */
}

/* a carrier's landing place on one axis: cell n of size pixels from origin, the glyph (twice the cell high, and as
   wide as the sprite makes it) centred on the cell */
static WORD scCell(WORD origin, WORD size, WORD n, WORD glyph) { return origin + n * size - ((glyph - size) >> 1); }

/* sprite lines the glyph has at frame t of rows at launch: the full rows (twice the cell high) until the last 8
   frames, then shrinking to rows / 2, so the frame on the cell (t = DUR) is exactly the cell's height and the
   console text that replaces it is the same size. Shifts only: no division on a 68000. */
#define SHRINK 8
static WORD scHeight(WORD rows, WORD t)
{
    WORD k = t - (DUR - SHRINK);
    if (k <= 0) return rows;
    if (k > SHRINK) k = SHRINK;
    return rows - (((rows - (rows >> 1)) * k) >> 3);
}

/* how far above (and left of) the cell the glyph's corner sits so that h sprite lines (2^lace screen lines each)
   are centred on a cell size screen lines high: 0 once the glyph is the cell's height */
static WORD scOff(WORD h, WORD lace, WORD size) { return ((h << lace) - size) >> 1; }

/* the n font lines of src stretched or squashed into h sprite lines: line j shows font line j * n / h, counted
   Bresenham style (no division); h == n copies, h == 2n doubles every line */
static void scLines(const UWORD *src, WORD n, UWORD *dst, WORD h)
{
    WORD j, f = 0, acc = 0;
    for (j = 0; j < h; j++) {
        dst[j] = src[f];
        for (acc += n; acc >= h; acc -= h) f++;
    }
}

#ifndef SC_HOST
struct Car { UBYTE ch; BYTE spr; WORD t, sx, sy, tx, ty; ULONG vb0, vb; };   /* vb0: VBCounter at launch, vb: on its cell */   /* spr -1: a space, lands with the carrier before it */

static struct ConUnit *cu;
static struct Window *win;
static struct ViewPort *vp;
static struct UCopList *list, *prevIns;
static struct TextFont *tf;
static BPTR out;
static WORD (*waitf)(WORD);
static struct SimpleSprite ss[NSPR];
static UWORD *img[NSPR], gl[NSPR][32];   /* gl: the glyph, one word per font line, unclipped */
static UBYTE got[NSPR], busy[NSPR];
static struct Car q[QN];
static WORD on, qh, qn, ql, since, col, row, cols, hs, lace, rows, gw, x0, y0, x1, y1, esc, ps;   /* ps: screen pixels a sprite pixel, as a shift */
static UWORD rs;
static BPTR dbg;   /* RAM:SuperType.carriers when it exists (V36+): the numbers behind every landing */

static ULONG fVB;   /* frame numbers for the debug log, scFrame: VBCounter at the last call, and since the last note */
static LONG fSteps, fN, fLate, fMax, fDbl, fHeld, fB0 = 999, fB1 = -1;

static void say(UBYTE c) { Write(out, &c, 1); }

static void note(const char *f, LONG a, LONG b, LONG c, LONG d, LONG e, LONG g)
{
    LONG v[6];
    if (!dbg) return;
    v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e; v[5] = g;
    VFPrintf(dbg, (STRPTR)f, v);
}

/* xorshift16; rnd(n) = 0..n-1 without a divide */
static WORD rnd(WORD n)
{
    rs ^= rs << 7; rs ^= rs >> 9; rs ^= rs << 8;
    return (WORD)(((WORD)(rs & 0x7fff) * n) >> 15);
}

static void sync(void) { col = cu->cu_XCP; row = cu->cu_YCP < cu->cu_YMax ? cu->cu_YCP : cu->cu_YMax; }

static void dropList(void)
{
    if (!list) return;
    Forbid(); vp->UCopIns = prevIns; Permit();
    RethinkDisplay();
    FreeCopList(list->FirstCopList);
    FreeMem(list, sizeof(*list));
    list = NULL;
}

/* no rainbow: colour 3 of every sprite pair is the text pen's colour inside the window, the stock values back on
   the line below it */
static void colours(void)
{
    static const WORD reg[4] = { 19, 23, 27, 31 };
    struct UCopList *u;
    WORD top = win->TopEdge, bot = top + win->Height - 1, k;
    WORD tp = rfProbe(cu);   /* the text pen vtcon really draws with: its unit keeps cu_FgPen at 1 */
    UWORD c = (UWORD)GetRGB4(vp->ColorMap, tp < 0 ? cu->cu_FgPen : tp);
    if (!(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) return;
    UCopperListInit(u, 12);
    CWAIT(u, top >> lace, 0);
    for (k = 0; k < 4; k++) CMOVE(u, *(UWORD *)(0xdff180 + 2 * reg[k]), c);
    CWAIT(u, (bot + 1) >> lace, 0);
    for (k = 0; k < 4; k++) CMOVE(u, *(UWORD *)(0xdff180 + 2 * reg[k]), (UWORD)GetRGB4(vp->ColorMap, reg[k]));
    CEND(u);
    prevIns = vp->UCopIns;
    Forbid(); vp->UCopIns = u; Permit();
    RethinkDisplay();
    list = u;
}

/* the console font's glyph for c into gl[s], or a blank (c 0, which also blanks the sprite at once) */
static void glyph(WORD s, UBYTE c)
{
    UWORD *d = gl[s];
    WORD r, b;
    UBYTE *cd = tf->tf_CharData;
    ULONG loc;
    WORD ch = c, lo = tf->tf_LoChar, hi = tf->tf_HiChar;
    for (r = 0; r < rows; r++) d[r] = img[s][2 + 2 * r] = img[s][3 + 2 * r] = 0;   /* rows >= the font's lines */
    if (!c) return;
    if (ch < lo || ch > hi) ch = hi + 1;   /* the font's default glyph */
    loc = ((ULONG *)tf->tf_CharLoc)[ch - lo];
    for (r = 0; r < tf->tf_YSize; r++) {
        UWORD w = 0, off = (UWORD)(loc >> 16), n = (UWORD)loc;
        UBYTE *p = cd + r * tf->tf_Modulo;
        for (b = 0; b < (WORD)n && b < 16; b++, off++) if (p[off >> 3] & (0x80 >> (off & 7))) w |= 0x8000 >> b;
        d[r] = w;
    }
}

/* sprite s's glyph, h sprite lines high (scHeight), at x, y, cut to the window's inner box (scClip): the visible
   part into the image, then moved */
static void place(WORD s, WORD x, WORD y, WORD h)
{
    UWORD *d = img[s] + 2, msk, ln[32];
    WORD ox, oy, nc, nl, nx, ny, j;
    scLines(gl[s], tf->tf_YSize, ln, h);
    scClip(x, y, x0, y0, x1 + gw, y1 + 2 * cu->cu_YRSize, ps, lace, h, &ox, &oy, &nc, &nl, &nx, &ny);
    if (nc <= 0 || nl <= 0) { nl = 0; nx = x0; ny = y0; }
    msk = nc >= 16 ? 0xffff : (UWORD)~(0xffff >> nc);
    for (j = 0; j < rows; j++) d[2 * j] = d[2 * j + 1] = j < nl ? (UWORD)(ln[oy + j] << ox) & msk : 0;
    MoveSprite(vp, &ss[s], nx, ny);
}

WORD scStart(struct ConUnit *u, BPTR o, WORD (*w)(WORD), WORD rainbow)
{
    struct Screen *scr;
    WORD i, ry;
    cu = u; out = o; waitf = w;
    win = cu->cu_Window; scr = win->WScreen; vp = &scr->ViewPort; tf = cu->cu_Font;
    if (!tf || tf->tf_XSize > 16 || tf->tf_YSize > 16 || !tf->tf_CharLoc) return 0;
    /* GetBitMapAttr is V39: a 1.3 machine has only planar screens */
    if (GfxBase->LibNode.lib_Version >= 39 && !(GetBitMapAttr(scr->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD)) return 0;
    hs = (vp->Modes & SUPERHIRES) ? 2 : (vp->Modes & HIRES) ? 1 : 0;
    lace = (vp->Modes & LACE) ? 1 : 0;
    /* rainbow on AGA: the band sets SPRES to the screen's resolution (supertype.c rbCopper through pcpSpres, as scBplcon3) */
    ps = rainbow && (GfxBase->ChipRevBits0 & GFXF_AA_ALICE) ? 0 : hs;
    ry = cu->cu_YRSize;
    rows = lace ? tf->tf_YSize : 2 * tf->tf_YSize;
    gw = tf->tf_XSize << ps;
    scEdge(win->LeftEdge + win->BorderLeft, win->TopEdge + win->BorderTop, hs, lace, &x0, &y0);
    x1 = win->LeftEdge + win->Width - win->BorderRight - gw;
    y1 = win->TopEdge + win->Height - win->BorderBottom - 2 * ry;
    if (x1 < x0 || y1 < y0) return 0;
    for (i = 0; i < NSPR; i++) {
        if (!(img[i] = AllocMem((4 + 2 * rows) * 2, MEMF_CHIP | MEMF_CLEAR))) continue;
        if (GetSprite(&ss[i], i + 1) != i + 1) { FreeMem(img[i], (4 + 2 * rows) * 2); img[i] = NULL; continue; }
        got[i] = 1; busy[i] = 0;
        ss[i].height = rows; ss[i].x = 0; ss[i].y = 0;
        ChangeSprite(vp, &ss[i], img[i]);   /* blank image: invisible until it carries a glyph */
        on = 1;
    }
    if (!on) return 0;
    rs = (UWORD)VBNOW() | 1;
    if (!rainbow) colours();
    cols = cu->cu_XMax + 1;
    qh = qn = ql = 0; since = GAP; esc = 0;
    sync();   /* the one read: the clear left the cursor at home, which is also what a unit that is never written says */
    if (DOSBase->dl_lib.lib_Version >= 36 && (dbg = Open("RAM:SuperType.carriers", MODE_OLDFILE))) {
        Close(dbg); dbg = Open("RAM:SuperType.carriers", MODE_NEWFILE);
    }
    note("win %ld,%ld %ldx%ld border l%ld t%ld\n", win->LeftEdge, win->TopEdge, win->Width, win->Height, win->BorderLeft, win->BorderTop);
    note("vp dx%ld dy%ld modes %lx font %ldx%ld sprite rows %ld\n", vp->DxOffset, vp->DyOffset, vp->Modes, tf->tf_XSize, tf->tf_YSize, rows);
    note("unit cursor %ld,%ld max %ld,%ld cell %ldx%ld\n", cu->cu_XCP, cu->cu_YCP, cu->cu_XMax, cu->cu_YMax, cu->cu_XRSize, cu->cu_YRSize);
    note("unit origin %ld,%ld box x %ld..%ld y %ld..%ld\n", cu->cu_XROrigin, cu->cu_YROrigin, x0, x1, y0, y1);
    conCursor(out, 1);   /* a cursor jumping ahead of the carriers breaks the illusion; scStop gives it back */
    return 1;
}

/* one frame: land what is due (in order), launch the next, move the rest, wait; 1 when the show must stop */
static WORD step(void)
{
    WORD i, k;
    /* on its cell (frame DUR) for a whole displayed frame (two vertical blanks since it was placed there, however
       many steps the time credit ran meanwhile): now the text */
    while (qn && ql && q[qh].t >= DUR && (q[qh].spr < 0 || VBNOW() - q[qh].vb >= 2)) {
        struct Car *c = &q[qh];
        if (c->spr >= 0) { glyph(c->spr, 0); busy[c->spr] = 0; }
        say(c->ch);
        if (c->spr >= 0) note("'%lc' lands x %ld y %ld, counted cursor %ld,%ld, flew %ld frames\n", c->ch, c->tx, c->ty, col, row,
                             (LONG)(VBNOW() - c->vb0));
        if (c->spr >= 0) {   /* frames shown since the last landing: >1 field apart, two or more steps in one, none */
            note("  frames %ld, late %ld (max %ld fields), doubled %ld, held %ld, beam %ld",
                 fN, fLate, fMax, fDbl, fHeld, fB0);
            note("..%ld\n", fB1, 0, 0, 0, 0, 0);
            fN = fLate = fMax = fDbl = fHeld = 0; fB0 = 999; fB1 = -1;
        }
        qh = (qh + 1) & (QN - 1); qn--; ql--;
    }
    for (i = 0, k = qh; i < ql; i++, k = (k + 1) & (QN - 1)) if (q[k].t < DUR && ++q[k].t == DUR) q[k].vb = VBNOW();
    while (ql < qn) {   /* launch: a space needs no sprite and lands with the carrier before it */
        struct Car *c = &q[(qh + ql) & (QN - 1)];
        if (c->ch == ' ') { c->spr = -1; c->t = DUR; ql++; continue; }
        if (since < GAP) break;
        for (i = 0; i < NSPR && (!got[i] || busy[i]); i++) ;
        if (i == NSPR) break;
        busy[i] = 1; c->spr = (BYTE)i; c->t = 0; c->vb0 = VBNOW(); since = 0; ql++;
        k = rnd(3);
        /* from just outside the left, right or top edge: scClip lets it fly in across the border */
        c->sx = k == 0 ? x0 - gw : k == 1 ? x1 + gw : x0 + rnd(x1 - x0 + 1);
        c->sy = k == 2 ? y0 - 2 * cu->cu_YRSize : y0 + rnd(y1 - y0 + 1);
        glyph(i, c->ch);
    }
    since++; fSteps++;
    return waitf(1);   /* the sprites move in scFrame, which tick() calls the moment the wait's vertical blank came */
}

/* the sprites to where the steps so far put them. Called by supertype.c's tick() straight after WaitTOF, before the
   rainbow poke and any console write: placing at the end of step() instead came after a varying amount of work (the
   rainbow poke every frame, a console Write every landing), so a move went in before the sprite DMA read its control
   words in some frames and after it in others: carriers held a frame, then jumped two. Steps the time credit ran
   between two blanks are never shown half done. The numbers (fields between calls, steps per call, beam lines) go
   into the landing notes. */
void scFrame(void)
{
    WORD i, k, x, y;
    ULONG v;
    LONG b;
    if (!on) return;
    v = VBNOW();
    if (dbg) {
        b = VBeamPos();
        if (fVB) { fN++; if (v - fVB > 1) fLate++; if ((LONG)(v - fVB) > fMax) fMax = (LONG)(v - fVB); }
        if (fSteps > 1) fDbl++;
        if (!fSteps && ql) fHeld++;
        if (b < fB0) fB0 = b;
    }
    fVB = v; fSteps = 0;
    for (i = 0, k = qh; i < ql; i++, k = (k + 1) & (QN - 1))
        if (q[k].spr >= 0) {
            WORD h = scHeight(rows, q[k].t), o = scOff(h, lace, cu->cu_YRSize);
            scPath(q[k].sx, q[k].sy, q[k].tx, q[k].ty, q[k].t, &x, &y);
            place(q[k].spr, x, y - o, h);
        }
    if (dbg && (b = VBeamPos()) > fB1) fB1 = b;
}

/* the show stopped: every queued byte out at once, sprites blank */
static void dump(void)
{
    while (qn) {
        struct Car *c = &q[qh];
        if (ql && c->spr >= 0) { glyph(c->spr, 0); busy[c->spr] = 0; }
        say(c->ch);
        qh = (qh + 1) & (QN - 1); qn--; if (ql) ql--;
    }
}

void scFlush(void)
{
    while (on && qn) if (step()) { dump(); scStop(); }   /* col and row already name the cell after the last landing */
}

void scPut(UBYTE c)
{
    struct Car *n;
    if (!on) { say(c); return; }
    if (esc || c == 0x1b || c == 0x9b || c < ' ' || c == 127 || (c >= 0x80 && c < 0xa0) || col >= cols) {
        WORD was = esc;
        if (esc) esc = !(c >= 0x40 && c <= 0x7e && c != '[');
        else if (c == 0x1b || c == 0x9b) esc = 1;
        scFlush();
        say(c);
        if (!was && !esc) scMove(c, cols, cu->cu_YMax, &col, &row);
        return;
    }
    if (qn == QN) { while (on && qn == QN) if (step()) { dump(); scStop(); } if (!on) { say(c); return; } }
    n = &q[(qh + qn) & (QN - 1)];
    n->ch = c; n->spr = -1; n->t = 0;
    n->tx = scCell(win->LeftEdge + cu->cu_XROrigin, cu->cu_XRSize, col, gw);
    n->ty = scCell(win->TopEdge + cu->cu_YROrigin, cu->cu_YRSize, row, cu->cu_YRSize);   /* the cell top: scOff centres */
    qn++; col++;
    /* pace: the byte's carrier is in the air before the next byte is read */
    while (on && ql < qn) if (step()) { dump(); scStop(); }
}

/* shortcut: the row is counted as text is queued, so the band reaches a row a little before its carriers land
   (an empty row shows no colour); count at touchdown if that is ever seen */
WORD scRow(void) { return row; }

void scStop(void)
{
    WORD i;
    if (!on) return;
    on = 0;
    dump();
    for (i = 0; i < NSPR; i++) {
        if (!got[i]) continue;
        /* point the sprite at graphics' own blank (as at boot) before its image memory goes: no dangling DMA */
        ss[i].height = 0; ss[i].x = 0; ss[i].y = 0;
        ChangeSprite(vp, &ss[i], GfxBase->copinit->sprstop);
        FreeSprite(i + 1);
        got[i] = 0;
    }
    WaitTOF(); WaitTOF();
    for (i = 0; i < NSPR; i++) if (img[i]) { FreeMem(img[i], (4 + 2 * rows) * 2); img[i] = NULL; }
    dropList();
    if (dbg) { Close(dbg); dbg = 0; }
    conCursor(out, 0);
}
#endif
