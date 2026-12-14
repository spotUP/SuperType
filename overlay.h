/* overlay.h -- private overlay bitplane on a band of screen lines (plan F7, F17), see overlay.c */
#ifndef OVERLAY_H
#define OVERLAY_H

/* after ovStart: row r of ovBuf is screen line ovTop + r, byte b of a row is screen bitmap byte column b */
extern UBYTE *ovBuf;
extern LONG ovOffx;   /* the band plane pointer is a row start + ovOffx (the fetch's first byte column) */
extern WORD ovBpr, ovTop, ovRows, ovDepth;   /* ovDepth: the screen depth; the band plane is plane ovDepth (pointer 0xe0 + 4 * ovDepth) */

#include "ovgeo.h"   /* ovFits */

/* 1 = plane allocated, list not yet on. same = 1: the caller sets every band row of the plane alike (SCANNER's
   column mask), so interlace is fine: both fields share one plane pointer and read the same rows */
WORD ovStartRows(struct ViewPort *vp, struct BitMap *bm, WORD top, WORD bot, WORD same);
#define ovStart(vp, bm, top, bot) ovStartRows(vp, bm, top, bot, 0)
/* ovStartRows flags: OV_SAME every band row alike (interlace allowed); OV_SOFT where no hardware plane fits (8 planes,
   BPU3, interlace) a soft overlay instead: the band XORed into the screen bitmap in the nearest pen (overlay.c) */
#define OV_SAME 1
#define OV_SOFT 2

#include "waitrow.h"   /* waitRow: the CWAIT line for a screen row */
/* What the console was written is on screen. vtcon paints at its next frame, not in the write, and the soft overlay
   reads and XORs the screen's pixels; a wait-for-char packet is vtcon's barrier (console.device paints in the write). */
void ovSync(void);
void ovOff(void);   /* soft overlay: take the shown image off the screen, before the console types (ovStop leaves the last frame; the console repaints only the cells it changes); else nothing */
void ovResync(void);   /* soft overlay: the screen under the band was cleared, draw the shown image again; else nothing */
/* 24-bit 0xRRGGBB <-> 12-bit 0xRGB: the high nibbles (a LOCT=0 write, which sets both nibbles), the low nibbles
   (the LOCT=1 write), and a 12-bit colour as 24 bits (x is xx) */
static UWORD ovHi(ULONG c) { return (UWORD)(((c >> 12) & 0xf00) | ((c >> 8) & 0xf0) | ((c >> 4) & 0xf)); }
static UWORD ovLo(ULONG c) { return (UWORD)(((c >> 8) & 0xf00) | ((c >> 4) & 0xf0) | (c & 0xf)); }
static ULONG ovRgb24(UWORD c)
{
    ULONG r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
    return (((r << 4) | r) << 16) | (((g << 4) | g) << 8) | (b << 4) | b;
}
/* the LOCT (low nibble) half for 12-bit band colour v on AGA: a screen pen's own colour, or the paper's, as its
   exact 24 bits (own, paper: those pens' 0xRRGGBB); any other v is x-is-xx (v again). Without it the paper under
   SCANNER showed rounded (vtcon (26,27,38) as 0x112, darker than the shell; owner AGA rig 33, W205) */
static UWORD ovLo24(UWORD v, ULONG own, ULONG paper)
{
    return v == ovHi(own) ? ovLo(own) : v == ovHi(paper) ? ovLo(paper) : v;
}
void ovColour24(ULONG rgb);   /* every overlay colour to 0xRRGGBB: 8 bits a gun on AGA, 12 bits shown on OCS/ECS */
void ovColour(UWORD rgb);   /* every overlay colour to rgb (12 bits); (re)installs the copper list when it changes */
/* overlay over pen lp (the paper: colour 2^d + lp) shows line[r] on overlay row r; overlay over any other pen i shows
   pens[i] (pen 0 c0 without pens); ink (or NULL): pen ip shows ink[r] on row r instead */
void ovLines(const UWORD *line, const UWORD *pens, const UWORD *ink, WORD ip, WORD lp);
/* a caller-built band list (copperletters.c): ovHead (wait ovTop, plane on), the caller's waits and moves inside
   the band, ovTail (wait below it, plane off, overlay colours back), CEND, then ovInstall puts it on in place of the
   previous list; ovStop takes it off */
void ovMove(struct UCopList *u, UWORD reg, UWORD v);   /* CMOVE to custom register reg (offset from 0xdff000) */
void ovWait(struct UCopList *u, WORD y);                /* CWAIT line y, column 0 */
void ovPoint(struct UCopList *u, WORD r);   /* 2 CMOVEs: the band plane fetches band row r from here on (barrel.c) */
#define OV_HT 56   /* copper instructions ovHead and ovTail may add on AGA (sprite bank, 24-bit restore): in every list's count */
void ovHead(struct UCopList *u);
void ovTail(struct UCopList *u);
/* after a 12-bit write of v to colour register reg: on AGA, when v is pen's own 12 bits, 3 moves set its low nibbles
   to pen's exact 24 bits (ovLo24); else none. Count 3 per call in the list size */
void ovPenLo(struct UCopList *u, UWORD reg, UWORD v, WORD pen);
void ovInstall(struct UCopList *u);
/* in-place frames (W245): ovSlots(rows, k) before the build, ovSlot(u, r, j) after move j of band line r (k moves
   per line, same order every line, none of those registers in the header), ovInstall; then per frame ovPoke(r, j, v)
   for the values that change and ovShow() once. ovStop frees them. 0 = no memory */
#define OV_SLOTK 4
WORD ovSlots(WORD rows, WORD k);
void ovSlot(struct UCopList *u, WORD r, WORD j);
void ovPoke(WORD r, WORD j, UWORD v);
void ovShow(void);
void ovStop(void);          /* idempotent: list off, screen restored, planes freed */

/* Double buffer (SHATTER, VECTOR: a plane cleared and redrawn each step must never be the one on display, W237).
   After ovStart, ovDouble takes a second plane and ovBuf is the hidden one: draw a whole step into it, then ovFlip
   shows it in colour rgb (12 bits) and points ovBuf at the other plane, which is off the display when ovFlip returns.
   ovBuf changes on every ovFlip: read it again. 0 = no chip memory: one plane as before, ovFlip only sets the colour. */
WORD ovDouble(void);
void ovFlip(UWORD rgb);

#endif
