/* rasterbars.h -- Raster Bars Behind Text (RASTERBARS), Real text model on the overlay plane, see rasterbars.c */
#ifndef RASTERBARS_H
#define RASTERBARS_H

#ifdef __VBCC__
/* WORD x WORD to LONG in one muls.w (38-70 cycles): vbcc makes (LONG)a * b a 32x32 multiply (~150-200) */
static LONG mulsw(__reg("d0") WORD a, __reg("d1") WORD b) = "\tmuls.w\td1,d0";
#else
#define mulsw(a, b) ((LONG)(WORD)(a) * (WORD)(b))
#endif
WORD rbSin(UWORD p);   /* 1024 * sin, phase 16384 per turn */
WORD rbCentre(UWORD f, WORD k, WORD mid, WORD swing);   /* line of beam k (0..2) at phase clock f: mid + swing * sin */
WORD sin10(UWORD p);   /* 1024 * sin(p * 2pi / 256): the one sine table, rbSin and SIN7 derive from it */
/* 127 * sin(i * 2pi / 64), rounded: COPPERLETTERS and WOBBLE (the old clSine table, same values) */
#define SIN7(i) ((WORD)((mulsw(sin10((UWORD)((i) << 2)), 127) + 512) >> 10))
WORD rbLight(UWORD c);                                  /* 1 = 12-bit row colour is light: its text pen goes black */

#ifndef RB_HOST
WORD rbarStart(struct ConUnit *cu);   /* 1 = overlay on, bars at level 0; the console types as usual */
void rbarFrame(WORD frames);          /* one display frame (frames real frames passed): move, fade, reinstall */
WORD rbarFade(void);                  /* start or continue the fade out; the level left (0 = gone) */
void rbarStop(void);                  /* idempotent: list off, colours back, plane freed */
UWORD narrow(ULONG c);                /* 24-bit colour to 12-bit 0x0RGB */
#endif

#endif
