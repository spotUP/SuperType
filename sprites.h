/* sprites.h -- Sprite Carriers effect (CARRIERS), carried glyphs in hardware sprites 1 to 7, see sprites.c */
#ifndef SPRITES_H
#define SPRITES_H

/* 1 when the effect can run in this console (a planar screen, a font at most 16 pixels wide and 16 lines high,
   at least one free sprite of 1..7); wait(frames) waits at SPEED and returns nonzero when the show must stop;
   rainbow 1: supertype.c's rainbow copper list colours the sprites (registers 19, 23, 27, 31), none is built here */
WORD scStart(struct ConUnit *cu, BPTR out, WORD (*wait)(WORD frames), WORD rainbow);
void scPut(UBYTE c);   /* one byte of text: carried to its cell, or written at once when it is not a glyph */
void scFlush(void);    /* land every carrier in flight now (at its normal pace) */
void scFrame(void);   /* tick() calls it right after WaitTOF: the sprites to their places for this frame */
void scMove(UBYTE c, WORD cols, WORD ymax, WORD *col, WORD *row);   /* the console cursor after byte c: counted, never read back */
WORD scRow(void);     /* the counted cursor row, also after scStop: the rainbow band ends there (cu_YCP stays 0 on vtcon) */
UWORD scBplcon3(UWORD screen, WORD hs);   /* the rainbow band's BPLCON3 from the screen's own, SPRES for carriers */
void scStop(void);     /* idempotent end: queued text written plainly, sprites freed, colours and cursor given back */

#endif
