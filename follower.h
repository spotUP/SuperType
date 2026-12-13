/* follower.h -- resident picture follower (plan 11.7, M4): detach, job hand-off, window tracking, see follower.c */
#ifndef FOLLOWER_H
#define FOLLOWER_H

/* one picture: mask (chip, ms bytes, bpr per row) drawn in pen fg on bg at x, y of win's RastPort, w by h;
   ry = the console's line height (scroll step).
   Colour (plan 11.4, read by the command in P4, applied by the follower through piccopper in P6): ckind PIC_C*
   (picture.h), ctab = h rows of cw words 0x0RGB (PCHG: pens 1..cw per line; STPC: pen 1 per strip of sw pixels;
   LINE: the run pens, then one pen per strip of sw pixels, see Pic),
   NULL when the picture keeps the stock pens (COLOUR=NONE, no or refused chunk, no memory). ctab lies in the mask
   block right after the mask, so freeing mask (ms bytes) frees it too. base = CMAP pens 0..nbase-1 (12-bit);
   back = BACKGROUND/S: the paper pen (bg; pen 0 when bg is 1..3) may take the colour table's paper (base[0]); depth = the picture's planes (2: drawn
   by BltBitMapRastPort, pixel value = pen; the mask is still the OR of both planes). x is on the 8-pixel copper
   grid of the screen when ctab is set. depth here is the drawn depth: 2 only when the planes were blitted (the
   window has 2 or more planes), else 1 (the mask in fg). The follower shows ctab for PCHG on depth 2 and for STPC
   (the ink is pen fg). Set by the follower for STPC before fFrag: hb = the CWAIT h of the picture's left edge,
   sc = colour clocks per strip; for PCHG: hb = the CWAIT h of the pen run (its last MOVE lands on the picture's first
   column, never left of the window), he = the CWAIT h of the put-back at the picture's right edge, lace = the
   screen is interlaced (entries on even rows only). LINE (depth 2): hb and sc as STPC, he = the first WAIT whose
   MOVE lands in the window (the run's leftmost place); pen 0 changes whatever back says (it is a picture pen) */
struct PicPens;
void picPensFree(struct PicPens *pp);   /* picture.c */

struct PJob {
    struct Window *win; UBYTE *mask; LONG ms; WORD x, y, w, h, bpr, ry; UBYTE fg, bg;
    UWORD *ctab; UWORD cw, sw, base[4]; UBYTE ckind, nbase, back, depth;
    UWORD hb, sc, he; UBYTE lace;
    UBYTE aga;   /* PIC_CLINE: AA chipset, as piccopper's pcpSet decides: a put-back MOVE costs 4 there (LOCT pair) */
    UBYTE nomid;   /* no copper slot mid-line (OCS/ECS hires 3+ planes, fNoMid): every pen at h 0, no strips, no put-back (W250) */
    UBYTE pb;   /* picBlit's pen of value 0 when nomid (picGroup: pens pb..pb+3, a multiple of 4), 0: pens 0..3 and the paper;
                   an h 0 MOVE recolours the whole scanline, so the window frame and text pens stay out of it (W250b) */
    WORD wrap;   /* PIC_CLINE: the copper line on beam line 256 (0: none); the line before it ends at the system's wrap WAIT */
    UWORD crun, ccyc;   /* PIC_CLINE: picture.h's Pic crun, ccyc */
    /* method S: depth planes spst bytes apart (the dithered picture, kept for compare and redraw) and its pens */
    UBYTE *spl; LONG spst; struct PicPens *pens;
};

/* what the follower sees of the window, copied under LockIBase: the screen bitmap (planar), the window's place
   on it, its inner area in window coordinates, and whether another layer is in front of the picture; scr = the
   window's Screen, sy = its TopEdge (not 0: dragged down, plan K5) */
struct PView { UBYTE *pl[8]; WORD bpr, depth, rows, wx, wy, top, bot, right; UBYTE front; void *scr; WORD sy; };

enum { F_OK, F_DAMAGED, F_MOVED, F_COVERED, F_GONE, F_CLOSED };
/* the job's colour state in the port, read by fHand: waiting, shown, stock pens by choice, refused (copper not
   ours: a foreign UCopIns or no registry slot), refused (no memory for the entry list), refused (strips the screen
   cannot time: interlaced, a strip shorter than one copper MOVE, ink pen 0 or above 31) */
enum { FS_WAIT, FS_SHOWN, FS_STOCK, FS_COPPER, FS_NOMEM, FS_STRIP, FS_LATER };   /* FS_LATER: looked, nothing to show yet */

/* the kept rainbow's mask from the screen planes (W251): bit = pen fg; returns the rows that hold only fg and bg */
WORD fMask(UBYTE *const *pl, WORD depth, WORD bpr, WORD sx, WORD sy, WORD w, WORD h, UBYTE fg, UBYTE bg, UBYTE *mask, WORD mbpr);
/* visible picture rows r0..r1 and width vw when the picture is at window row y; 0 when nothing is visible */
WORD fVis(const struct PJob *j, const struct PView *v, WORD y, WORD *r0, WORD *r1, WORD *vw);
/* where the picture is: F_OK, F_DAMAGED (rows show the background), F_MOVED (*ny = new window row after a
   scroll), F_COVERED (other content, a layer in front) or F_GONE (cleared, scrolled out, overwritten).
   phase picks which of every n-th row is sampled, so all rows are seen over a few steps */
WORD fLook(const struct PJob *j, const struct PView *v, WORD phase, WORD *ny);
/* the fragment of picture rows r0..r1 with picture row 0 on screen row line, sorted as piccopper wants. Per row
   PCHG: pen 0 (back only) and pens 1..cw from h hb, put back (PCP_REST) from h he when he <= 0xe2, on LACE even
   rows only (an odd first row on its pair's line); STPC: pen 0 at h 0 (back only), then: pen fg per strip from h hb, sc apart, for the
   strips that start left of vw (the visible width) and up to h 0xe2, then pen fg back after the last (PCP_REST:
   the line's h 0 colour, another client's line-wide colour on pen fg or the stock).
   e has room for (r1 - r0 + 1) * (cw + 6) entries; returns the count */
struct PcpEnt;
LONG fFrag(const struct PJob *j, WORD line, WORD r0, WORD r1, WORD vw, struct PcpEnt *e);

#ifndef FOL_HOST
/* the command side: hand j to the follower, starting it when none runs; always takes j (frees it on failure).
   Waits for the colour state, 10 seconds at most. NULL when a follower has the job and its colour is shown (or stock
   by choice), else the reason in one line (failure, or colour refused: the follower keeps the job, stock pens) */
const char *fHand(struct PJob *j);
/* the child side: entry() calls it first when the seglist was started by fHand */
extern struct PPort *fChild;
LONG fRun(struct PPort *p);
/* QUIT: Ctrl-C to a running follower; 1 when one was found */
WORD fQuit(void);
void fGone(void);
/* the starting command calls it last: the follower may then unload the shared seglist */
void fDone(void);
#endif

#endif
