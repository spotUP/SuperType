/* rasterbars.c -- Raster Bars Behind Text (RASTERBARS/S), plan 2.1 "Raster Bars Behind Text", draft
 * supertype-drafts/effects.js 'raster-bars'. Real text model (plan 0.3): the console types the text
 * as usual; nothing here touches it. The overlay plane (overlay.c) is set over the whole window interior, so there
 * the background shows overlay colour 2^d and every text pen i shows colour 2^d + i. Per scanline the copper
 * rewrites colour 2^d (colour 4 on a 4-colour Workbench) with three swinging laser beams (laser.c, ported from
 * the Up Rough demo system's copper lasers): red, green and blue Model/Thamoz OR-bars, each a dim halo, a
 * saturated core and a white centre, added into a per-line light field that fades as an afterglow, so crossing
 * beams go white and leave a short trail. The bars' ground is black (W248): the window's paper colour fades to black
 * with the level (rbGround) and the beams blend over that by their own strength (laserOver). Colours 2^d + i keep the pens; the text pen moves with the level,
 * row by row, to black over a light band row and white over a dark one (rbLight), never washing into the band. Bars therefore run behind the letters and stop at the window border, where the
 * plane ends. Level fades in over 30 frames at the start and out over 40 at the end.
 *
 * Only V33 calls (overlay.c, GetRGB4). Colours are 12 bits; on AGA a LOCT=0 write sets both nibbles.
 * shortcut: the list is rebuilt and RethinkDisplay'd every frame (as the rainbow, rbCopper); in-place pokes if a
 *   68000 cannot keep up (plan 5.4).
 * shortcut: interlace, depth > 4 and a screen with no fetch slot for one more plane get no bars (overlay.c limits); the text types plainly coloured.
 */
#ifndef RB_HOST
#include <exec/exec.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include "overlay.h"
#include "laser.h"
#include "rowfall.h"
#endif
#include "rasterbars.h"

/* Q[i] = round(1024 * sin(i * pi / 128)), a quarter wave; phase is 256 per turn */
static const WORD Q[65] = {
    0, 25, 50, 75, 100, 125, 150, 175, 200, 224, 249, 273, 297, 321, 345, 369, 392, 415, 438, 460, 483, 505, 526,
    548, 569, 590, 610, 630, 650, 669, 688, 706, 724, 742, 759, 775, 792, 807, 822, 837, 851, 865, 878, 891, 903,
    915, 926, 936, 946, 955, 964, 972, 980, 987, 993, 999, 1004, 1009, 1013, 1016, 1019, 1021, 1023, 1024, 1024 };

WORD sin10(UWORD p)
{
    p &= 255;
    if (p < 64) return Q[p];
    if (p < 128) return Q[128 - p];
    if (p < 192) return (WORD)-Q[p - 128];
    return (WORD)-Q[256 - p];
}

/* draft: mid + swing * sin(f * 0.031 + k * 2.09); the phase clock f gains 81 a frame (81/64 table steps = 0.031
   rad), k adds a third turn (5461/64 steps = 2.09 rad); 16384 is one turn, so the 16-bit clock wraps cleanly */
/* 1024 * sin, phase 16384 per turn: the table interpolated over its 64 sub-steps (also vector.c) */
WORD rbSin(UWORD p)
{
    UWORD i = p >> 6;
    LONG s = sin10(i);
    s += ((sin10((UWORD)(i + 1)) - s) * (LONG)(p & 63)) >> 6;
    return (WORD)s;
}

WORD rbCentre(UWORD f, WORD k, WORD mid, WORD swing)
{
    LONG s = rbSin((UWORD)(f + (UWORD)(k * 5461u)));
    return (WORD)(mid + (WORD)(((LONG)swing * s + 512) >> 10));
}


/* 1 = a 12-bit row colour reads light (luma ~ 5r + 9g + 2b of 240, shifts only), so its text pen goes black */
WORD rbLight(UWORD c)
{
    UWORD r = (UWORD)(c >> 8), g = (UWORD)((c >> 4) & 15), b = (UWORD)(c & 15);
    return (WORD)((r << 2) + r + (g << 3) + g + (b << 1) >= 120);
}

/* the bars' ground: the paper colour p taken to black by the level a (0..256), back again as the bars fade out */
ULONG rbGround(ULONG p, WORD a)
{
    UWORD k = (UWORD)(256 - a);
    return ((((p >> 16) & 255) * k >> 8) << 16) | ((((p >> 8) & 255) * k >> 8) << 8) | ((p & 255) * k >> 8);
}

/* the text and paper pens of the bars: the measured ones, each on its own replaced by the unit's when not known. After
   a clear to another paper no text pen is measured yet; paper 0 was then assumed and no pixel showed the bars (W248) */
void rbPens(WORD *ink, WORD *paper, WORD cuInk, WORD cuPaper, WORD n)
{
    if (*ink < 0 || *ink >= n) *ink = cuInk;
    if (*paper < 0 || *paper >= n) *paper = cuPaper < n ? cuPaper : 0;
}

#ifndef RB_HOST
ULONG mix(ULONG a, ULONG b, WORD t);   /* supertype.c: a to b by t / 256, per 8-bit gun */

#define MAXL 1024
static UWORD *line, pens[16], *inks;   /* inks: the text pen per row */
static ULONG bg, fg;
static struct Window *win;
static WORD on, fgPen, lp, n, a, out, wl, wt, ww, wh;   /* lp: the paper pen */
static UWORD f;                           /* wave phase clock, laserPhaseStep a frame */
static UBYTE *fr, *fgr, *fb;   /* per-line light field: beams added, afterglow fading */
/* line, inks, fr, fgr, fb: one block of 7 x band rows, AllocMem'd in rbarStart and freed in rbarStop
   (not BSS: 7 KB taken by every SuperType run); show() is the only reader, the copper list gets copies */
static UWORD *blk;
static LONG blkSize;
static ULONG ramp[3][LASER_WORDS];
static WORD shift;

static ULONG wide(UWORD c) { return ((ULONG)(c & 0xf00) * 0x1100) | ((ULONG)(c & 0xf0) * 0x110) | ((c & 0xf) * 0x11); }
UWORD narrow(ULONG c) { return (UWORD)(((c >> 12) & 0xf00) | ((c >> 8) & 0xf0) | ((c >> 4) & 0xf)); }

/* one 50 Hz frame of the light field: afterglow fade, then the beams added at phase f */
static void step(void)
{
    WORD k, mid = ovRows >> 1, swing = mid - 4;
    if (swing < 0) swing = 0;
    laserFade(fr, ovRows, shift); laserFade(fgr, ovRows, shift); laserFade(fb, ovRows, shift);
    if (a) for (k = 0; k < 3; k++) laserAdd(fr, fgr, fb, ovRows, ramp[k], rbCentre(f, k, mid, swing));
}

static void show(void)
{
    WORD r;
    UWORD dark, light;
    ULONG ground = rbGround(bg, a);
    dark = narrow(mix(fg, 0, a)); light = narrow(mix(fg, 0xffffff, a));
    for (r = 0; r < ovRows; r++) {
        line[r] = laserOver(ground, fr[r], fgr[r], fb[r], a);
        inks[r] = rbLight(line[r]) ? dark : light;
    }
    ovLines(line, pens, inks, fgPen, lp);
}

WORD rbarStart(struct ConUnit *cu)
{
    struct Screen *scr;
    struct BitMap *bm;
    WORD x0, x1, t, b, i, ry;
    UBYTE *row;
    if (on) return 1;
    win = cu->cu_Window; scr = win->WScreen; bm = scr->RastPort.BitMap;
    ry = scr->ViewPort.RasInfo->RyOffset;
    t = win->TopEdge + win->BorderTop; b = win->TopEdge + win->Height - win->BorderBottom - 1;
    x0 = win->LeftEdge + win->BorderLeft; x1 = win->LeftEdge + win->Width - win->BorderRight - 1;
    if (b - t + 1 > MAXL || x0 < 0 || x1 >= scr->Width || x1 < x0) return 0;
    blkSize = 7L * (b - t + 1);
    if (!(blk = AllocMem(blkSize, MEMF_PUBLIC))) return 0;
    if (!ovStart(&scr->ViewPort, bm, t - ry, b - ry)) { FreeMem(blk, blkSize); blk = NULL; return 0; }
    line = blk; inks = line + ovRows;
    fr = (UBYTE *)(inks + ovRows); fgr = fr + ovRows; fb = fgr + ovRows;
    row = ovBuf;
    for (i = x0; i <= x1; i++) row[i >> 3] |= (UBYTE)(0x80 >> (i & 7));
    for (i = 1; i < ovRows; i++) CopyMem(row, ovBuf + (LONG)i * ovBpr, ovBpr);
    n = 1 << bm->Depth;
    for (i = 0; i < n; i++) pens[i] = (UWORD)GetRGB4(scr->ViewPort.ColorMap, i);
    /* the pens vtcon really draws with (rfProbe, measured before the clear): its unit keeps cu_FgPen/cu_BgPen at 1/0
       while text and paper use pens of its own, so the bars went over pen 0 and no pixel showed them (AGA rig 33) */
    fgPen = rfProbe(cu); lp = rfPaper;
    rbPens(&fgPen, &lp, cu->cu_FgPen, cu->cu_BgPen, n);
    bg = wide(pens[lp]); fg = fgPen < n ? wide(pens[fgPen]) : 0;
    wl = win->LeftEdge; wt = win->TopEdge; ww = win->Width; wh = win->Height;
    for (i = 0; i < 3; i++)   /* Model/Thamoz colours: red, green, blue; halo 12 lines, core 3, Up Rough's glow 102 */
        laserRamp(ramp[i], i == 0 ? 255 : 0, i == 1 ? 255 : 0, i == 2 ? 255 : 0, 12, 3, 256, 102, 255, 160);
    for (i = 0; i < ovRows; i++) fr[i] = fgr[i] = fb[i] = 0;
    shift = laserFadeShift(16);   /* afterglow x 15/16 a frame */
    f = 0; a = 0; out = 0; on = 1;
    step(); show();
    return 1;
}

void rbarFrame(WORD frames)
{
    WORD st;
    if (!on) return;
    /* plan 5.5: a moved or resized window drops the band at once; the text goes on */
    if (win->LeftEdge != wl || win->TopEdge != wt || win->Width != ww || win->Height != wh) { rbarStop(); return; }
    /* W246: the field steps once per real frame, the copper list is rebuilt once. Stepping once per call let a slow
       machine (A500: several frames a rebuild) jump the beams many rows, leaving separate thin stripes, and fade the
       afterglow only once per call, so the trails stayed several times longer and covered the whole window.
       shortcut: at most 8 frames are drawn per call (the phase still moves by all of them), raise if d > 8 is usual */
    st = laserPhaseStep(81, 128);   /* 81 / 64 table steps: the draft's 0.031 rad */
    if (frames > 8) { f = (UWORD)(f + st * (frames - 8)); frames = 8; }
    while (frames-- > 0) {
        f = (UWORD)(f + st);
        if (out) { if ((a -= 7) < 0) a = 0; }   /* 256 / 40 frames */
        else if ((a += 9) > 256) a = 256;      /* 256 / 30 frames */
        step();
    }
    show();
}

WORD rbarFade(void) { out = 1; return on ? a : 0; }

void rbarStop(void)
{
    ovStop();
    if (blk) { FreeMem(blk, blkSize); blk = NULL; }
    on = 0;
}
#endif
