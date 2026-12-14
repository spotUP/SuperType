/* SuperType -- Type with effects, Kickstart 1.3+ (V33), 68000, no startup code, no C library.
 * Below exec 37 (one branch, `v37`): own argument parser, Write for messages, no stack swap, no ENV: line.
 * Rainbow needs graphics 39; without it the plain typewriter runs.
 *
 * MVP effect, Human Typist with Rainbow Pen:
 *  - the text is typed through the shell's own console, so it always ends as real console text;
 *  - typewriter rhythm: a constant rate, pauses at punctuation and newline, about 1 key in 40 a typo that is
 *    corrected with a backspace;
 *  - a user copper list re-colours the console's text pen on every scanline from the first typed row down to
 *    the cursor row (the Happy Cursor method, whole scanlines), scrolling the colour wheel; after the text it
 *    holds, then fades back to the pen's own colour and is removed;
 *  - RTG has no copper: deeper than 8 bits the typed rows' text pixels are recoloured in software through
 *    cybergraphics.library, scanline by scanline in the same wheel (rtgPaint); the console scrolls and redraws its
 *    own text, so scrolled text keeps being repainted and redrawn text is plain until the next frame paints it;
 *    8-bit RTG, BLACK on RTG, or a planar pen beyond 31: plain typewriter;
 *  - redirected output, TO or PLAIN: a plain copy, as Type writes it.
 * Ctrl-C aborts, Ctrl-D finishes the text at once. A rerun with QUIT or SPEED and no file reaches the running copy.
 * entry() must stay the first function in the file: with no startup code DOS jumps to the first byte.
 */
#include <exec/exec.h>
#include <exec/execbase.h>
#include <hardware/intbits.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/rdargs.h>
#include <dos/var.h>
#include <devices/conunit.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include "vbcount.h"
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "dotmatrix.h"
#include "rowfall.h"
#include "picture.h"
#include "piccopper.h"
#include "follower.h"
#include "sprites.h"
#include "rasterbars.h"
#include "copperletters.h"
#include "eat.h"
#include "melt.h"
#include "cracktro.h"
#include "reveal.h"

#define PORTNAME "SuperType"
#define STACK 16384
#define WHEEL 192

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
struct GfxBase *GfxBase;
struct IntuitionBase *IntuitionBase;

struct STPort { struct MsgPort mp; WORD speed; };
/* Version tag for the Version command; not static so the linker keeps it. */
const char stVersion[] = "$VER: SuperType 1.0.1 (14.12.2026)";
static const char tmpl[] = "FROM/M,TO/K,COLOUR=COLOR/K,SPEED/K/N,SEED/K/N,PLAIN/S,SCRIPT/S,QUIT/S,PRINTER/S,PICTURE/S,FALLINGROWS/S,CARRIERS/S,SCANNER/S,RASTERBARS/S,COPPERLETTERS/S,BLACK/S,EAT/S,BARRELROLL/S,WOBBLE/S,MELT/S,SHATTER/S,VECTOR/S,CRACKTRO/S,CLICK/S,ONCE/S,REVEAL/K,BORDER/K,SHOWREEL/S,BACKGROUND/S,KEEP/K";
enum { A_FROM, A_TO, A_COLOUR, A_SPEED, A_SEED, A_PLAIN, A_SCRIPT, A_QUIT, A_PRINTER, A_PICTURE, A_FALL, A_CARRIERS, A_SCAN, A_RASTER, A_COPPER, A_BLACK, A_EAT, A_BARREL, A_WOBBLE, A_MELT, A_SHATTER, A_VECTOR, A_CRACK, A_CLICK, A_ONCE, A_REVEAL, A_BORDER, A_REEL, A_BACK, A_KEEP, A_N };
static const char usage[] = "SuperType FROM/M,TO/K,COLOUR=RAINBOW|NONE,SPEED=<percent>,SEED=<n>,PLAIN/S,SCRIPT/S,QUIT/S,PRINTER/S,PICTURE/S,FALLINGROWS/S,CARRIERS/S,SCANNER/S,RASTERBARS/S,COPPERLETTERS/S,BLACK/S,EAT/S,BARRELROLL/S,WOBBLE/S,MELT/S,SHATTER/S,VECTOR/S,CRACKTRO/S,CLICK/S,ONCE/S,REVEAL=<style>,BORDER=ON|OFF,SHOWREEL/S,BACKGROUND/S,KEEP=ON|OFF\n";

static struct StackSwapStruct sss;
static APTR stackMem;
static LONG rc;
static struct STPort *stp;
static BPTR out, inFh;
static UBYTE plain, script, broke, skip, esc, dm, yield, sc, cl, fxBroke, rbar, black, reel;
static UBYTE ibuf[512], obuf[512], pb[84];
static LONG ilen, ipos, olen;
static WORD pblen, pbpos;
static UWORD rs = 0xace1;
static LONG credit;
static ULONG lastVB;
volatile ULONG stVB;   /* vbcount.h: the frame count below graphics 39, counted by vbInt (vtasm.s) */
extern void vbInt(void);
static struct Interrupt vbi;
static UBYTE vbOn;
/* rainbow */
static struct ConUnit *cu;
static struct Window *win;
static struct ViewPort *vp;
static struct PcpEnt *rbE;   /* the band's fragment (rbCopper), rbCap entries */
static LONG rbCap;
static WORD rbSlot = -1;   /* the rainbow's piccopper slot, -1 none */
static UWORD rbSp;   /* the SPRES the slot was given (pcpSpres) */
static WORD rb, pen, aga, startRow, nl, shift, fade;
static WORD tcol, trow;   /* the typed rainbow's cursor, counted as sprites.c counts it (cu_YCP stays 0 on vtcon) */
static UBYTE carried;   /* CARRIERS ran: the band row comes from sprites.c (scRow), also through the fade */
static ULONG stock;
static UWORD tHi[WHEEL], tLo[WHEEL];   /* rbCopper: the wheel's colours at tFade/tStock */
static WORD tFade = -1;
static void say(const char *s);
static WORD rbTop, rbCy;   /* rbCopper's last band: its first text row and the cursor row (rbKeep) */
static UBYTE keep = 1;   /* KEEP=ON|OFF: the rainbow stays on the typed rows after exit (W251), default on */
static WORD rbAge = 2;   /* real frames since the band's last rbCopper (tick): the first tick draws it */
static ULONG tStock;
static const UWORD spReg[4] = { 19, 23, 27, 31 };   /* colour 3 of each sprite pair: CARRIERS' glyphs (sprites.c) */

/* the rainbow on RTG deeper than 8 bits (rtgPaint): the Happy Cursor cgx method, its stubs copied (no shared lib) */
static UBYTE rbRtg;
static ULONG tRgb[WHEEL];   /* the wheel's colours at tFade/tStock, 24 bits */
static ULONG rtgPaper;   /* the paper's colour: every other pixel in the typed rows is text */
static UBYTE rtgPaperOk;   /* rtgPaper measured (rtgMajor) since rbStart */
static UBYTE *rtgBuf;   /* one scanline of RGB bytes, rtgCap bytes */
static LONG rtgCap;
static struct Library *CyberGfxBase;
static void cgxReadArr(__reg("a6") struct Library *b, __reg("a0") APTR dst, __reg("d0") UWORD dx, __reg("d1") UWORD dy,
                       __reg("d2") UWORD mod, __reg("a1") struct RastPort *rp, __reg("d3") UWORD x, __reg("d4") UWORD y,
                       __reg("d5") UWORD w, __reg("d6") UWORD h, __reg("d7") ULONG fmt) = "\tjsr\t-120(a6)";
static void cgxWriteArr(__reg("a6") struct Library *b, __reg("a0") APTR src, __reg("d0") UWORD sx, __reg("d1") UWORD sy,
                        __reg("d2") UWORD mod, __reg("a1") struct RastPort *rp, __reg("d3") UWORD x, __reg("d4") UWORD y,
                        __reg("d5") UWORD w, __reg("d6") UWORD h, __reg("d7") ULONG fmt) = "\tjsr\t-126(a6)";

static UBYTE v37;
static UBYTE *argPtr;
static LONG argLen;

static LONG work(void);
static struct Task *me;

/* exec StackSwap for exec below 37 (it has none), as libnix swapstack and SAS/C c.o do it by hand: swap
   tc_SPLower/tc_SPUpper (b) with stk_Lower/stk_Upper, and SP with stk_Pointer. 68000 code; call it in Forbid */
static void swap13(__reg("a0") struct StackSwapStruct *s, __reg("a1") APTR *b) =
    "\tmove.l\t(a1),d0\n\tmove.l\t(a0),(a1)\n\tmove.l\td0,(a0)\n"
    "\tmove.l\t4(a1),d0\n\tmove.l\t4(a0),4(a1)\n\tmove.l\td0,4(a0)\n"
    "\tmove.l\tsp,d0\n\tmove.l\t8(a0),sp\n\tmove.l\td0,8(a0)";
/* a macro, not a function: a function would return through the other stack */
#define SWAP() do { if (v37) StackSwap(&sss); else { Forbid(); swap13(&sss, &me->tc_SPLower); Permit(); } } while (0)

LONG entry(__reg("a0") UBYTE *ap, __reg("d0") LONG al)
{
    SysBase = *(struct ExecBase **)4;
    if (fChild) return fRun(fChild);   /* started by fHand from this seglist: the picture follower */
    argPtr = ap; argLen = al;
    if (!(DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 33))) return RETURN_FAIL;
    v37 = SysBase->LibNode.lib_Version >= 37;   /* StackSwap, ReadArgs, PrintFault, GetVar, DoPkt */
    me = FindTask(NULL);
    rc = RETURN_FAIL;
    /* RethinkDisplay overflowed a 4000-byte stack in Happy Cursor (fd61c16); a shell command gets about that, and the
       1.3 shell ignores a $STACK: cookie. Only statics between the two swaps: the compiler addresses locals on SP */
    if ((UBYTE *)me->tc_SPUpper - (UBYTE *)me->tc_SPLower >= STACK) rc = work();
    else if ((stackMem = AllocMem(STACK, MEMF_PUBLIC))) {
        sss.stk_Lower = stackMem;
        sss.stk_Upper = (ULONG)stackMem + STACK;
        sss.stk_Pointer = (APTR)sss.stk_Upper;
        SWAP();
        rc = work();
        SWAP();
        FreeMem(stackMem, STACK);
    }
    CloseLibrary((struct Library *)DOSBase);
    fDone();   /* last: the follower frees this code once it is set */
    return rc;
}

/* Headers with function bodies go below entry: no startup code (-nostdlib), so the hunk runs from its first
   byte, and a static function placed above entry ran instead of it (the shell said "Unknown command") */
#include "border.h"
#include "fxstep.h"
#include "rbband.h"   /* needs WHEEL */
#include "rtgpaint.h"
#include "upcmd.h"   /* vtcon handler/: one slash line to the UP-Term window (BORDER) */

/* xorshift16: SEED gives repeatable runs; rnd(n) = 0..n-1 without a divide */
WORD rnd(WORD n)
{
    rs ^= rs << 7; rs ^= rs >> 9; rs ^= rs << 8;
    return (WORD)(((ULONG)rs * (UWORD)n) >> 16);
}

/* yield: a console Write keeps us and the console handler ready back to back (nothing to read or wait for between
   buffers), so every task below our priority stops (on the A500 the ram-handler, and wasabid's tail read behind it);
   one tick asleep per buffer lets them run */
static void flush(void) { if (olen > 0) { Write(out, obuf, olen); if (yield) Delay(1); } olen = 0; }
static void putPlain(UBYTE c) { obuf[olen++] = c; if (olen == sizeof(obuf)) flush(); }

ULONG hue(WORD p)
{
    UWORD f, v, u, r, g, b;
    while (p < 0) p += WHEEL;
    while (p >= WHEEL) p -= WHEEL;
    f = p & 31; v = f * 8 + (f >> 2); u = 255 - v;
    switch (p >> 5) {
    case 0: r = 255; g = v; b = 0; break;
    case 1: r = u; g = 255; b = 0; break;
    case 2: r = 0; g = 255; b = v; break;
    case 3: r = 0; g = u; b = 255; break;
    case 4: r = v; g = 0; b = 255; break;
    default: r = 255; g = 0; b = u; break;
    }
    return ((ULONG)r << 16) | ((ULONG)g << 8) | b;
}

/* a to b by t/256, per 8-bit gun */
ULONG mix(ULONG a, ULONG b, WORD t)
{
    ULONG o = 0;
    WORD k;
    for (k = 16; k >= 0; k -= 8) {
        UWORD x = (UWORD)((a >> k) & 255), y = (UWORD)((b >> k) & 255);
        o |= (ULONG)((UWORD)(x * (UWORD)(256 - t) + y * (UWORD)t) >> 8) << k;
    }
    return o;
}

/* the screen's own BPLCON3 as loaded, from the merged hardware list first (as overlay.c reads FMODE): the DspIns
   copy said 0C60 where the hardware list loads 0C20 (rig 32), and the band wrote that until the frame's end.
   shortcut: the first 0x106 of the frame, the front screen's; read the viewport's own if screens are stacked.
   sysReg is the same read for any register (PRINTER reads BPLCON4); dflt when neither list loads it. */
WORD sysReg(struct ViewPort *v, UWORD reg, WORD dflt)
{
    struct CopList *cl;
    struct cprlist *h = GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
    WORD i;
    if (h) for (i = 0; i < h->MaxCount && h->start[2 * i] != 0xffff; i++)
        if ((h->start[2 * i] & 0x1ff) == reg) return h->start[2 * i + 1];
    for (cl = v->DspIns; cl; cl = cl->Next)
        for (i = 0; i < cl->Count; i++)
            if (!(cl->CopIns[i].OpCode & 3) && (cl->CopIns[i].DESTADDR & 0x1fe) == reg)
                return cl->CopIns[i].DESTDATA;
    return dflt;
}

WORD bplcon3(struct ViewPort *v) { return sysReg(v, 0x106, 0x0c00); }

/* one frame of the rainbow: every scanline of the typed rows gets its colour, as one piccopper fragment (the
   follower's way, fShow): the merge puts the stock colour back below the band, pcpSet pokes when only the colours
   moved, a new list and one RethinkDisplay when the layout did. With CARRIERS the sprite colours follow the same
   wheel over the whole inner window, one held colour per text row (rbband.h: the A500 could not write 5 entries
   per scanline every update), so a carrier lands in its row's colour; outside the typed rows the pen keeps
   its stock colour. On AGA every entry carries its low nibbles (24 bits), and with carriers on a high resolution
   screen the slot owns SPRES on its lines (pcpSpres): sprite pixels of the screen's resolution (sprites.c ps 0). */
/* the typed rows' scanlines on the screen, y0..y1, clipped to the window's inner bottom bot */
static void rbRows(WORD *y0, WORD *y1, WORD *bot)
{
    WORD top = startRow, ry = cu->cu_YRSize;
    /* the cursor row: vtcon hands out a ROM unit it never writes through (cu_YCP stays 0, owner rig 32: only the
       first row in colour), so the counted row: sprites.c's with CARRIERS, put's (scMove) for the typed text */
    WORD cy = carried ? scRow() : trow;
    if (cy - nl < top) top = cy - nl;   /* the window scrolled: the typed rows moved up */
    if (top < 0) top = 0;
    rbTop = top; rbCy = cy;
    *y0 = win->TopEdge + cu->cu_YROrigin + top * ry;
    *y1 = win->TopEdge + cu->cu_YROrigin + (cy + 1) * ry - 1;
    *bot = win->TopEdge + win->Height - win->BorderBottom - 1;
    if (*y1 > *bot) *y1 = *bot;
}

/* the wheel's colours change only with the fade: once, not per line */
static void rbWheel(void)
{
    WORD r;
    if (fade == tFade && stock == tStock) return;
    for (r = 0; r < WHEEL; r++) {
        ULONG c = mix(mix(hue(r), 0xffffff, 90), stock, fade << 3);
        tRgb[r] = c;
        tHi[r] = (UWORD)(((c >> 12) & 0xf00) | ((c >> 8) & 0xf0) | ((c >> 4) & 0xf));
        tLo[r] = (UWORD)(PCP_LO | ((c >> 8) & 0xf00) | ((c >> 4) & 0xf0) | (c & 0xf));
    }
    tFade = fade; tStock = stock;
}

static void rbCopper(void)
{
    WORD y0, y1, a, b, bot, ry = cu->cu_YRSize, r, hs, nr, p, ps;
    UWORD sp;
    LONG n, need;
    UBYTE regs[8];
    rbRows(&y0, &y1, &bot);
    a = sc ? win->TopEdge + win->BorderTop : y0; b = sc ? bot : y1;
    if (b < a) return;
    need = (LONG)(b - a + 1) * (sc ? 5 : 1);
    if (need > rbCap) {
        if (rbE) FreeMem(rbE, rbCap * sizeof(*rbE));
        rbCap = 0;
        if (!(rbE = AllocMem(need * sizeof(*rbE), MEMF_PUBLIC))) return;
        rbCap = need;
    }
    if (rbSlot < 0 && (rbSlot = pcpOpen(vp)) < 0) { rb = 0; return; }   /* registry full or another version */
    hs = (vp->Modes & SUPERHIRES) ? 2 : (vp->Modes & HIRES) ? 1 : 0;
    sp = sc && aga && hs ? (UWORD)(PCP_SPRES | (hs + 1) << 6) : 0;   /* as scBplcon3: a lores screen keeps its SPRES */
    if (sp != rbSp) pcpSpres(rbSlot, rbSp = sp);
    rbWheel();
    for (r = 1, nr = 0; r < 32; r++)   /* by register: a line's entries sorted; the pen on a sprite register once */
        if ((sc && r >= 19 && !((r - 19) & 3)) || r == pen) regs[nr++] = (UBYTE)r;
    ps = sc && pen >= 19 && !((pen - 19) & 3);   /* the pen is a carrier register: every line has it */
    p = (a - y0) * 3 + shift;   /* hue()'s wrap, no division (68000) */
    while (p < 0) p += WHEEL;
    while (p >= WHEEL) p -= WHEEL;
    n = rbBand(rbE, a, b, y0, y1, win->TopEdge + cu->cu_YROrigin, ry, regs, nr, pen, ps, sc, p, tHi, tLo, aga);
    pcpSet(rbSlot, rbE, n);
}

/* one frame of the rainbow on RTG deeper than 8 bits: no copper, so every text pixel of the typed rows (not the
   paper) gets its scanline's colour from the same wheel, through cybergraphics.library on the window's own
   RastPort with its layer locked; each scanline is read, recoloured in the buffer and written back in one
   WritePixelArray, only when a pixel changed (a WriteRGBPixel per pixel was ~5 s a screen). The console draws
   through the same layer lock, so no glyph lands between the read and the write. The console scrolls and redraws
   its text itself: scrolled text is repainted where it lands, and redrawn text is plain until the next frame. */
static void rtgPaint(void)
{
    struct RastPort *rp = win->RPort;
    WORD y0, y1, bot, y, x, p, n, x0 = cu->cu_XROrigin, w = cu->cu_XRExtant - cu->cu_XROrigin + 1;
    /* the cursor's cell, never painted: the console takes its cursor away by complementing the cell again, so a
       painted block came back as a coloured square (rig 8) */
    WORD cy0, cx0 = tcol * cu->cu_XRSize, cx1 = cx0 + cu->cu_XRSize;
    rbRows(&y0, &y1, &bot);
    cy0 = win->TopEdge + cu->cu_YROrigin + trow * cu->cu_YRSize;
    if (y1 > win->TopEdge + cu->cu_YRExtant) y1 = win->TopEdge + cu->cu_YRExtant;
    if (y1 < y0 || w < 1) return;
    if ((LONG)w * 3 > rtgCap) {
        if (rtgBuf) FreeMem(rtgBuf, rtgCap);
        rtgCap = 0;
        if (!(rtgBuf = AllocMem((LONG)w * 3, MEMF_PUBLIC))) { rb = 0; return; }
        rtgCap = (LONG)w * 3;
    }
    rbWheel();
    p = rtgPos(0, shift);
    LockLayerRom(win->WLayer);   /* graphics.library: no layers.library base needed */
    if (!rtgPaperOk) {   /* the paper from the first band line, before anything is painted */
        cgxReadArr(CyberGfxBase, rtgBuf, 0, 0, (UWORD)(w * 3), rp, (UWORD)x0, (UWORD)(y0 - win->TopEdge), (UWORD)w, 1, 0);
        rtgPaper = rtgMajor(rtgBuf, w);
        /* and the text's colour from its first pixel, for the fade and the restore; no glyph yet: next frame */
        for (y = y0; y <= y1 && !rtgPaperOk; y++) {
            ULONG v;
            WORD in = y >= cy0 && y < cy0 + cu->cu_YRSize;
            cgxReadArr(CyberGfxBase, rtgBuf, 0, 0, (UWORD)(w * 3), rp, (UWORD)x0, (UWORD)(y - win->TopEdge), (UWORD)w, 1, 0);
            if ((v = rtgFirstInk(rtgBuf, w, rtgPaper, in ? cx0 : 0, in ? cx1 : 0)) != 0xffffffffUL) { stock = v; rtgPaperOk = 1; }
        }
        if (!rtgPaperOk) { UnlockLayerRom(win->WLayer); return; }
        rbWheel();
    }
    for (y = y0; y <= y1; y++) {
        ULONG c = tRgb[p];
        UBYTE *q = rtgBuf;
        WORD wy = y - win->TopEdge, in = y >= cy0 && y < cy0 + cu->cu_YRSize;
        cgxReadArr(CyberGfxBase, rtgBuf, 0, 0, (UWORD)(w * 3), rp, (UWORD)x0, (UWORD)wy, (UWORD)w, 1, 0);   /* RECTFMT_RGB */
        for (x = 0, n = 0; x < w; x++, q += 3) {
            ULONG v = (ULONG)q[0] << 16 | (ULONG)q[1] << 8 | q[2];
            if (v != c && !(in && x >= cx0 && x < cx1) && rtgInk(v, rtgPaper)) { q[0] = (UBYTE)(c >> 16); q[1] = (UBYTE)(c >> 8); q[2] = (UBYTE)c; n++; }
        }
        if (n) cgxWriteArr(CyberGfxBase, rtgBuf, 0, 0, (UWORD)(w * 3), rp, (UWORD)x0, (UWORD)wy, (UWORD)w, 1, 0);
        if ((p += 3) >= WHEEL) p -= WHEEL;
    }
    UnlockLayerRom(win->WLayer);
}

/* the console unit behind our output: the handler answers ACTION_DISK_INFO with its console IORequest (as
   Happy Cursor's learn()); only a real console.device request with a window counts */
/* DoPkt is V36: below 37 the 1.3 way, a StandardPacket through the process's own port */
static LONG pkt(struct MsgPort *port, LONG act, LONG a1, LONG a2)
{
    struct MsgPort *me = &((struct Process *)FindTask(NULL))->pr_MsgPort;
    struct StandardPacket *sp;
    LONG r;
    if (v37) return DoPkt(port, act, a1, a2, 0, 0, 0);
    if (!(sp = AllocMem(sizeof(*sp), MEMF_PUBLIC | MEMF_CLEAR))) return 0;
    sp->sp_Msg.mn_Node.ln_Name = (char *)&sp->sp_Pkt;
    sp->sp_Pkt.dp_Link = &sp->sp_Msg; sp->sp_Pkt.dp_Port = me;
    sp->sp_Pkt.dp_Type = act; sp->sp_Pkt.dp_Arg1 = a1; sp->sp_Pkt.dp_Arg2 = a2;
    PutMsg(port, &sp->sp_Msg); WaitPort(me); GetMsg(me);
    r = sp->sp_Pkt.dp_Res1;
    FreeMem(sp, sizeof(*sp));
    return r;
}

static struct ConUnit *conUnit(void)
{
    struct FileHandle *fh = BADDR(out);
    struct InfoData *id = AllocMem(sizeof(*id), MEMF_PUBLIC | MEMF_CLEAR);
    struct ConUnit *u = NULL;
    if (!id) return NULL;
    if (fh && fh->fh_Type && pkt(fh->fh_Type, ACTION_DISK_INFO, MKBADDR(id), 0)) {
        struct IOStdReq *io = (struct IOStdReq *)id->id_InUse;
        if (io && !((ULONG)io & 1) && TypeOfMem(io) && io->io_Device && TypeOfMem(io->io_Device) && io->io_Unit
            && io->io_Unit != (struct Unit *)-1 && ((struct ConUnit *)io->io_Unit)->cu_Window)
            u = (struct ConUnit *)io->io_Unit;
        pkt(fh->fh_Type, ACTION_UNDISK_INFO, 0, 0);
    }
    FreeMem(id, sizeof(*id));
    return u;
}

/* the pens before the clear: vtcon (it answers its own GWINSZ packet, the ROM console refuses it) keeps
   cu_FgPen/cu_BgPen at 1/0 while it draws in pens of its own, so the window is measured (rfProbe); the ROM console
   draws in the unit's pens, and the scan cost the A500 hires 4-plane window about 0.7 s (W122, rigtest_m3 gate) */
static WORD isVtcon(void)
{
    struct FileHandle *fh = BADDR(out);
    UWORD ws[4];   /* vtcon's vt_winsize: rows, cols, pixel width, height */
    return fh && fh->fh_Type && pkt(fh->fh_Type, ACTION_VTCON_GWINSZ, fh->fh_Arg1, (LONG)ws);
}

static WORD prePen(void)
{
    if (isVtcon()) return rfProbe(cu);
    rfPaper = cu->cu_BgPen;
    return cu->cu_FgPen;
}

static UBYTE rbLate;   /* BLACK: the rainbow's pen is measured from the first typed glyph (rbLatePen), no copper before */
static WORD tPen = -1;   /* the text pen work() measured before the clear (rfProbe), -1: none */
static WORD picInk = -2;   /* that measure for picBlit when the clear keeps the paper (no BLACK), -2: picBlit measures */
/* soft: BARRELROLL, WOBBLE, SHATTER, VECTOR. Above depth 4 they draw by the soft overlay (overlay.c OV_SOFT), which
   takes any pen: the pen > 31 limit is the rainbow copper's (registers 1-31), so it does not stop them (vtcon on an
   8-plane screen draws in pen 223, which left rb 0 and the four effects typing plainly). CARRIERS passes it too: its
   sprites' colour 3 (registers 19-31) take the per-row band whatever the pen, and without rb scStart never ran, so
   CARRIERS in a vtcon window at depth 8 typed plainly. rbCopper leaves a pen past 31 out of the band (regs 1-31 only).
   shortcut: the landed text keeps pen 223's stock colour; colouring it needs BPLCON3 bank entries in piccopper */
static void rbStart(WORD soft)
{
    struct Screen *scr;
    ULONG t[3];
    if (!(cu = conUnit())) return;
    win = cu->cu_Window; scr = win->WScreen; vp = &scr->ViewPort;
    /* the pen vtcon really draws with (rfProbe, measured before the clear): its unit keeps cu_FgPen at 1 while the
       text uses a pen of its own (11 on AGA), so the rainbow coloured a register no text pixel used. Nothing measured: the unit's pen.
       Not measured again here: the window is blank after the clear, and a second scan cost the A500 about 4 s (W117) */
    pen = tPen;
    if (pen < 1) pen = cu->cu_FgPen;
    /* below V39 only PRINTER, FALLINGROWS, SCANNER, BARRELROLL, SHATTER get here (colour is 0): no GetBitMapAttr/GetRGB32 (Line-F 8000000B on 1.3), dmStart checks */
    if (GfxBase->LibNode.lib_Version < 39) { rb = 1; return; }
    if (pen < 1) return;
    if (!(GetBitMapAttr(scr->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD)) {
        /* RTG: no copper. Deeper than 8 bits rtgPaint recolours the pixels; 8 bits has no spare pens for a smooth
           wheel, and BLACK's text pen is only known from its first glyph (rbLatePen counts planar pens): plain */
        if (black || GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH) <= 8) return;
        if (!CyberGfxBase && !(CyberGfxBase = OpenLibrary("cybergraphics.library", 40))) return;
        rtgPaperOk = 0;   /* rtgPaint measures it */
        rbRtg = 1;
    } else if (pen > 31 && !(soft && scr->RastPort.BitMap->Depth > 4)) return;
    GetRGB32(vp->ColorMap, pen, 1, t);
    stock = ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24);
    aga = (GfxBase->ChipRevBits0 & GFXF_AA_ALICE) != 0;
    startRow = cu->cu_YCP;
    tcol = cu->cu_XCP; trow = cu->cu_YCP < cu->cu_YMax ? cu->cu_YCP : cu->cu_YMax;   /* the one read, as sprites.c sync() */
    rb = 1;
    /* BLACK: tPen is the old text's pen (measured before the clear), BLACK's escapes put the new text in another one
       (vtcon maps SGR pens through its own spare pens): the copper waits for the first typed glyph to measure (W241) */
    rbLate = black;
}

/* the pens of a cell on the typed row, counted by pen */
static void rbCell(LONG *h, WORD col)
{
    WORD x0 = cu->cu_XROrigin + col * cu->cu_XRSize, y0 = cu->cu_YROrigin + trow * cu->cu_YRSize, x, y;
    for (x = 0; x < 32; x++) h[x] = 0;
    for (y = 0; y < cu->cu_YRSize; y++) for (x = 0; x < cu->cu_XRSize; x++) h[ReadPixel(win->RPort, x0 + x, y0 + y) & 31]++;
}

/* the pen of the first glyph typed after BLACK's escapes: the copper goes on that register from here. Measured in
   the glyph's own cell (h0: that cell before the write), once the cell changed and holds still for two frames:
   vtcon draws some frames after the Write, so a scan of the whole window at once read the OLD screen's text, a
   different pen from run to run (W241-B). The cursor must have moved on (the next cell differs from the blank one after
   it): the cleared cell under vtcon's block cursor holds two pens too, the cursor's the larger. A cell that never changes (the same glyph was there) is taken after 25
   frames; nothing measured in 3 s: plain text, no copper on a wrong pen */
static void rbLatePen(const LONG *h0)
{
    LONG h[32], prev[32], q[32], r[32];
    ULONG t[3];
    WORD i, k, same, moved, p = -1, bg;
    rbLate = 0;
    for (k = 0; k < 32; k++) prev[k] = -1;
    for (i = 0; i < 150 && p < 0; i++) {
        WaitTOF();
        rbCell(h, tcol);
        for (same = 1, moved = 0, k = 0; k < 32; k++) {
            if (h[k] != prev[k]) same = 0;
            if (h[k] != h0[k]) moved = 1;
            prev[k] = h[k];
        }
        if (same && (moved || i >= 25) && (p = clTwo(h, 32, &bg)) >= 0) {
            rbCell(q, tcol + 1); rbCell(r, tcol + 2);
            for (same = 1, k = 0; k < 32; k++) if (q[k] != r[k]) same = 0;
            if (same) p = -1;
        }
    }
    if (p < 1) { rb = 0; return; }
    pen = p;
    GetRGB32(vp->ColorMap, pen, 1, t);
    stock = ((t[0] >> 8) & 0xff0000) | ((t[1] >> 16) & 0xff00) | (t[2] >> 24);
}

/* KEEP (W251): the typed band goes to the resident follower as a PIC_CSLINE job: the mask is the band's text pixels
   in the pen, ctab the wheel's colour per scanline (frozen, no fade). The follower moves it with a scroll, drops rows
   that leave the window and drops it all on a clear (ESC c, cls), window close or QUIT. The cursor row stays out:
   the prompt lands there and would read as other content. 1 when the follower shows it (fHand waits for that),
   so rbStop after it leaves no gap. shortcut: pens 16..31 (4 bits a pen in ccyc), 12-bit colour on AGA, the last
   row of text without a newline is not kept; a kept rainbow and a followed picture replace each other */
static WORD rbKeep(void)
{
    struct BitMap *bm;
    struct PJob *j;
    UBYTE *mask;
    UWORD *ct;
    const char *why;
    WORD ry, x, y, w, h, bpr, r, k, p, bg, bot;
    LONG ms;
    if (rbSlot < 0 || pen < 1 || pen > 15) return 0;
    rbCopper();   /* rbTop and rbCy of the final text */
    ry = cu->cu_YRSize;
    bg = rfPaper >= 0 && rfPaper < 32 ? rfPaper : cu->cu_BgPen;
    x = cu->cu_XROrigin; w = cu->cu_XRExtant - x + 1;
    y = cu->cu_YROrigin + rbTop * ry; h = (rbCy - rbTop) * ry;
    bot = win->Height - win->BorderBottom;
    while (h > 0 && y + h > bot) h -= ry;
    if (h <= 0 || w <= 0 || bg == pen) return 0;
    bpr = (WORD)(((w + 15) >> 4) << 1);
    ms = (LONG)bpr * h + 2 * h;
    if (!(mask = AllocMem(ms, MEMF_CHIP | MEMF_CLEAR))) return 0;   /* chip: the follower's damage redraw blits it */
    ct = (UWORD *)(mask + (LONG)bpr * h);   /* in the mask's block: fFree frees both */
    bm = win->WScreen->RastPort.BitMap;
    r = fMask(bm->Planes, bm->Depth > 8 ? 8 : bm->Depth, (WORD)bm->BytesPerRow, win->LeftEdge + x, win->TopEdge + y, w, h,
              (UBYTE)pen, (UBYTE)bg, mask, bpr);
    for (k = 0; k + ry <= r; k += ry) ;   /* whole text rows, no divide */
    if (!k || !(j = AllocMem(sizeof(*j), MEMF_PUBLIC | MEMF_CLEAR))) { FreeMem(mask, ms); return 0; }
    for (r = 0, p = shift; r < k; r++) {   /* as rbCopper: band line 0 at shift, 3 a line */
        ct[r] = tHi[p];
        if ((p += 3) >= WHEEL) p -= WHEEL;
    }
    j->win = win; j->mask = mask; j->ms = ms; j->x = x; j->y = y; j->w = w; j->h = k; j->bpr = bpr; j->ry = ry;
    j->fg = (UBYTE)pen; j->bg = (UBYTE)bg; j->depth = 1;
    j->ctab = ct; j->ckind = PIC_CSLINE; j->cw = 1; j->ccyc = (UWORD)pen;
    if (!(why = fHand(j))) return 1;   /* fHand took j either way */
    say("SuperType: "); say(why); say("\n");
    return 0;
}

static WORD rbInk;   /* the text pen while the rainbow's text is typed in another one (rbSwap), 0: not swapped */

/* W254: the copper's colours belong to the text only. Where no copper slot fits mid-line (fNoMid) the MOVE at h 0
   recolours every pixel of that pen on the scanline, and the ROM console's text pen is the window frame's too. So the
   text is typed in a pen the frame does not use; rbBack puts it back. vtcon draws in a pen of its own already.
   shortcut: other windows' pixels in that pen still take the colours; with 2 planes there is no free pen. */
static void rbSwap(void)
{
    struct Screen *s = win->WScreen;
    struct DrawInfo *d;
    char e[6] = "\033[30m";
    WORD p = 0;
    if (isVtcon() || !fNoMid(vp, (WORD)s->RastPort.BitMap->Depth) || !(d = GetScreenDrawInfo(s))) return;
    if (pen != cu->cu_BgPen) p = rbAlt(pen, (WORD)s->RastPort.BitMap->Depth, d->dri_Pens, (WORD)d->dri_NumPens);
    FreeScreenDrawInfo(s, d);
    if (!p) return;
    rbInk = pen; pen = p;   /* stock stays the text pen's colour: the fade ends where rbBack goes on */
    e[3] = (char)('0' + p); say(e);
}

/* the typed cells back in the text pen: plane 2 cleared, the cursor's own cell left alone; the window was cleared
   before the rainbow, so rows 0.. hold nothing else */
static void rbBack(void)
{
    struct RastPort rp;
    char e[6] = "\033[30m";
    WORD x = cu->cu_XROrigin, y = cu->cu_YROrigin, cy = y + trow * cu->cu_YRSize;
    if (!rbInk) return;
    rp = *win->RPort;
    rp.Mask = 4;
    SetAPen(&rp, 0); SetDrMd(&rp, JAM1);
    if (trow > 0) RectFill(&rp, x, y, cu->cu_XRExtant, cy - 1);
    if (tcol > 0) RectFill(&rp, x, cy, x + tcol * cu->cu_XRSize - 1, cy + cu->cu_YRSize - 1);
    pen = rbInk; rbInk = 0;
    e[3] = (char)('0' + pen); say(e);
}

/* one idempotent restore for every exit path */
static void rbStop(void)
{
    if (rbRtg) {   /* the text back in its stock colour, also after Ctrl-C/D mid-band */
        WORD f = fade;
        if (rb) { fade = 32; rtgPaint(); fade = f; }
        if (rtgBuf) { FreeMem(rtgBuf, rtgCap); rtgBuf = NULL; rtgCap = 0; }
        rbRtg = 0;
    }
    if (rbSlot >= 0) {
        /* the band at stock first (the fade's last step, no wait), on every exit: piccopper leave() re-merges without
           rebuilding the hardware list, so a break mid-rainbow left the last poke's colours on screen (ST-CTRLC-DARK) */
        WORD f = fade;
        UBYTE s = sc;
        fade = 32; sc = 0;   /* sc 0: the band alone, as a normal end after scStop */
        rbCopper();
        fade = f; sc = s;
    }
    if (rbInk) rbBack();   /* before the copper goes: the pen's stock colour never shows (W254) */
    if (rbSlot >= 0) { pcpClose(rbSlot); rbSlot = -1; }   /* the stock colours come back through the merge */
    if (rbE) { FreeMem(rbE, rbCap * sizeof(*rbE)); rbE = NULL; rbCap = 0; }
    rbSp = 0;
    rb = 0;
    rbAge = 2;   /* a band started again draws on its first tick */
}

static void tick(void)
{
    ULONG v, s;
    WORD d;
    WaitTOF();
    if (sc) scFrame();   /* first, before any other work: the carriers' moves land in this frame every frame */
    v = VBNOW();
    d = (WORD)(v - lastVB > 50 ? 50 : v - lastVB);   /* real frames: a slow step skips ahead, never slows the text */
    if (d < 1) d = 1;
    lastVB = v;
    credit += (LONG)(d * stp->speed);
    if ((shift -= 2 * d) < 0) shift += WHEEL;
    if (rb && !rbLate && (rbAge += d) >= 2) { rbAge = 0; if (rbRtg) rtgPaint(); else rbCopper(); }   /* every 2nd real frame (W210: A1200 cost); shift still moves 2 a frame */
    if (rbar) rbarFrame(d);
    if (cl) clFrame(fade, d);
    s = SetSignal(0, SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_D);
    if (s & SIGBREAKF_CTRL_C) {
        if (cl) { clStop(); cl = 0; fxBroke = skip = plain = 1; }   /* as fxWait: the rest plainly, then the break */
        else if (rbar) fxBroke = skip = plain = 1;                 /* RASTERBARS: the same, off below */
        else broke = 1;
    }
    if (s & SIGBREAKF_CTRL_D) { skip = 1; plain = 1; rbStop(); clStop(); cl = 0; }
    if (rbar && skip) { rbarStop(); rbar = 0; }
}

/* wait frames at SPEED 100 */
static void wait(WORD frames)
{
    WORD need = frames * 100;
    while (!broke && !skip && credit < need) tick();
    credit -= need;
    if (credit > 0 && skip) credit = 0;
}

/* typed text: written, and the cursor counted for the rainbow band (rb implies cu, rbStart) */
static void put(UBYTE c)
{
    LONG h0[32];
    WORD late = rb && rbLate && c > ' ';
    if (late) rbCell(h0, tcol);
    Write(out, &c, 1);
    if (late) rbLatePen(h0);
    if (rb) scMove(c, cu->cu_XMax + 1, cu->cu_YMax, &tcol, &trow);
}

static void say(const char *t) { LONG n = 0; while (t[n]) n++; Write(Output(), (APTR)t, n); }

/* PrintFault, or below 37 (no Fault text in ROM) "<hdr>: error <code>" */
static void fault(LONG code, const char *hdr)
{
    static const UWORD p10[] = { 10000, 1000, 100, 10, 1 };
    UBYTE d[8];
    UWORD c = (UWORD)code;   /* DOS codes fit 16 bits; subtraction: no divide helper without a C library */
    WORD k, n = 0;
    if (v37) { PrintFault(code, (STRPTR)hdr); return; }
    if (code == ERROR_BREAK) { say("***Break\n"); return; }
    for (k = 0; k < 5; k++) {
        UBYTE x = '0';
        while (c >= p10[k]) { c -= p10[k]; x++; }
        if (x > '0' || n || k == 4) d[n++] = x;
    }
    d[n++] = '\n'; d[n] = 0;
    if (hdr) { say(hdr); say(": "); }
    say("error "); say((char *)d);
}

/* below 37 (no ReadArgs): the same template into the same array. Words split on blanks, "..." quotes,
   KEY=value or KEY value, keywords in any case; every other word is a FROM file.
   shortcut: no quotes after "=" and no BCPL "*" escapes; add them if a 1.3 user needs them */
static UBYTE abuf[256];
static UBYTE *afrom[16];
static LONG anum[A_N];
static WORD oldArgs(LONG *a)
{
    static const char *const kw[] = { "TO", "COLOUR", "COLOR", "SPEED", "SEED", "PLAIN", "SCRIPT", "QUIT", "PRINTER", "PICTURE", "FALLINGROWS", "CARRIERS", "SCANNER", "RASTERBARS", "COPPERLETTERS", "BLACK", "EAT", "BARRELROLL", "WOBBLE", "MELT", "SHATTER", "VECTOR", "CRACKTRO", "CLICK", "ONCE", "REVEAL", "BORDER", "SHOWREEL", "BACKGROUND", "KEEP" };
    static const UBYTE slot[] = { A_TO, A_COLOUR, A_COLOUR, A_SPEED, A_SEED, A_PLAIN, A_SCRIPT, A_QUIT, A_PRINTER, A_PICTURE, A_FALL, A_CARRIERS, A_SCAN, A_RASTER, A_COPPER, A_BLACK, A_EAT, A_BARREL, A_WOBBLE, A_MELT, A_SHATTER, A_VECTOR, A_CRACK, A_CLICK, A_ONCE, A_REVEAL, A_BORDER, A_REEL, A_BACK, A_KEEP };
    /* counted from the table: a literal 11 left CARRIERS out on 1.3, where it was opened as a file */
    enum { NKW = sizeof(kw) / sizeof(kw[0]) };
    typedef char kwSlot[sizeof(slot) == NKW ? 1 : -1];   /* kw and slot stay in step */
    /* the /K items of tmpl, one bit per slot: a key here takes the next word (BORDER was a switch here on 1.3,
       which handed -1 to bdWant as a string); add a bit whenever tmpl gains a /K */
    const ULONG VALSLOTS = 1L << A_TO | 1L << A_COLOUR | 1L << A_SPEED | 1L << A_SEED | 1L << A_REVEAL | 1L << A_BORDER | 1L << A_KEEP;
    typedef char slotsFit[A_N <= 32 ? 1 : -1];
    UBYTE *w[40], *p = abuf, *q;
    WORD nw = 0, nf = 0, i, k;
    LONG n = argLen < (LONG)sizeof(abuf) - 1 ? argLen : (LONG)sizeof(abuf) - 1;
    for (i = 0; i < n; i++) abuf[i] = argPtr[i];
    abuf[n] = 0;
    while (*p && nw < 40) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '\n' || *p == '\r') break;
        if (*p == '"') { w[nw++] = ++p; while (*p && *p != '"' && *p != '\n') p++; }
        else {
            w[nw++] = p;
            while (*p > ' ' && *p != '=') p++;
            if (*p == '=') { *p++ = 0; if (nw < 40) w[nw++] = p; while (*p > ' ') p++; }   /* "=" makes a key: checked below */
        }
        if (*p) *p++ = 0;
    }
    for (i = 0; i < nw; i++) {
        for (k = 0; k < NKW; k++) {
            const char *c = kw[k];
            for (q = w[i]; *c && (*q & 0xdf) == *c; q++, c++) ;
            if (!*c && !*q) break;
        }
        if (k == NKW) { if (nf >= 15) return 0; afrom[nf++] = w[i]; continue; }
        if (!(VALSLOTS >> slot[k] & 1)) { a[slot[k]] = -1; continue; }   /* /S switch */
        if (++i >= nw) return 0;   /* key with no value */
        if (slot[k] == A_SPEED || slot[k] == A_SEED) {
            LONG v = 0, neg = 0;
            q = w[i];
            if (*q == '-') { neg = 1; q++; }
            if (!*q) return 0;
            for (; *q; q++) { if (*q < '0' || *q > '9') return 0; v = v * 10 + (*q - '0'); }
            anum[slot[k]] = neg ? -v : v;
            a[slot[k]] = (LONG)&anum[slot[k]];
        } else a[slot[k]] = (LONG)w[i];
    }
    afrom[nf] = NULL;
    if (nf) a[A_FROM] = (LONG)afrom;
    return 1;
}

static void typeChar(UBYTE c)
{
    static const char keys[] = "asdfghjklqwertyuiop";
    if (broke) return;
    if (plain) { putPlain(c); return; }
    if (sc) { scPut(c); if (c == '\n') nl++; return; }   /* CARRIERS: sprites.c carries each glyph and writes it on touchdown */
    if (dm) {   /* PRINTER: dotmatrix.c prints and reveals whole pages */
        if (c == '\n') nl++;
        /* SHOWREEL: the Vector Text heading has landed, Copper Letters takes the copper for the body */
        if (!(dm = (UBYTE)dmPut(c)) && reel && !plain) cl = (UBYTE)clStart(cu);
        return;
    }
    if (esc || c == 0x1b || c == 0x9b) {   /* escape sequences go out whole, no typos, no time */
        esc = !(esc && c >= 0x40 && c <= 0x7e && c != '[');
        Write(out, &c, 1);   /* not put: an escape byte does not move the counted cursor (as scPut) */
        return;
    }
    /* shortcut: a typo on the last column wraps, and the backspace does not come back up a row; track the column
       if that is ever seen */
    if (c > ' ' && c < 127 && rnd(40) == 0) {
        put(keys[rnd(sizeof(keys) - 1)]); wait(6 + rnd(4));
        if (broke) return;
        put('\b'); wait(3);
        if (plain) { putPlain(c); return; }
    }
    put(c);
    if (c == '\n') nl++;
    wait(c == '\n' ? 6 : (c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?') ? 4 + rnd(4) : 1);
}

/* the end of COPPERLETTERS, RASTERBARS and FALLINGROWS: the effect keeps running (tick drives it) until a key in the
   Shell or a left/right mouse button press and release, then the usual teardown; Ctrl-C ends it as during the text.
   The caller checks IsInteractive(Input()) and inScript() first: a script or a pipe has no one to press, so it ends as ONCE */
/* the CLI is reading a script (Execute, NewCLI FROM, Startup-Sequence), not its console; V33 fields */
static WORD inScript(void)
{
    struct CommandLineInterface *c = (struct CommandLineInterface *)BADDR(((struct Process *)FindTask(NULL))->pr_CLI);
    return (WORD)(c && c->cli_CurrentInput != c->cli_StandardInput);
}

static void holdUser(void)
{
    struct FileHandle *fh = BADDR(Input());
    volatile UBYTE *pra = (volatile UBYTE *)0xbfe001;   /* CIA-A PRA bit 6: 0 = left button down */
    volatile UWORD *pot = (volatile UWORD *)0xdff016;   /* POTGOR bit 10: 0 = right button down */
    WORD down = 0, raw;
    UBYTE c;
    /* raw: any key counts, not only Return, and the key is not echoed; ours to swallow, so it never reaches the Shell */
    raw = (WORD)(fh && fh->fh_Type && pkt(fh->fh_Type, ACTION_SCREEN_MODE, DOSTRUE, 0));
    /* bytes already waiting are not the key that ends the hold: typed ahead before the command was read, the rest of
       the line, or a console report, all of which the raw switch hands over at once (owner rig 32: the first run in a
       new Shell window ended the hold before it showed). Ctrl-C among them still breaks */
    while (WaitForChar(Input(), 0) && Read(Input(), &c, 1) == 1) {
        clNote("hold: dropped pending byte %lx\n", c, 0);
        if (c == 3) Signal(FindTask(NULL), SIGBREAKF_CTRL_C);
    }
    clNote("hold: raw %ld\n", raw, 0);
    while (!broke && !skip) {
        tick();
        if (WaitForChar(Input(), 0)) {
            WORD key = 0;
            while (WaitForChar(Input(), 0) && Read(Input(), &c, 1) == 1)   /* the whole sequence (cursor keys are several bytes) */
                if (c == 3) Signal(FindTask(NULL), SIGBREAKF_CTRL_C); else { key = 1; clNote("hold: key byte %lx\n", c, 0); }   /* raw ^C as a byte: the next tick breaks */
            if (key) break;
        }
        if (rfRelease((WORD)(!(*pra & 0x40) || !(*pot & 0x0400)), &down)) { clNote("hold: mouse button\n", 0, 0); break; }
    }
    clNote("hold: end, break %ld skip %ld\n", broke, skip);
    if (raw) pkt(fh->fh_Type, ACTION_SCREEN_MODE, DOSFALSE, 0);
}

/* PRINTER, FALLINGROWS, CARRIERS, SCANNER, BARRELROLL: Ctrl-C ends the effect (the page or glyphs in flight land as text), the rest of
   the text is printed plainly, then the break is reported */
static WORD fxWait(WORD frames) { wait(frames); if (broke) { broke = 0; fxBroke = skip = plain = 1; } return skip; }

void fxSync(void) { credit = 0; lastVB = VBNOW(); }
WORD fxNext(WORD f, WORD st, WORD end) { return fxAhead(&credit, f, st, end); }

static LONG getch(void)
{
    if (pbpos < pblen) return pb[pbpos++];
    if (ipos >= ilen) {
        if (broke || (SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
            if (!(dm || sc || rbar || cl)) { broke = 1; return -1; }
            /* a break between waits (an @{wait} tag, a buffer refill): the same end as fxWait, effect first */
            SetSignal(0, SIGBREAKF_CTRL_C); broke = 0; fxBroke = skip = plain = 1;
            if (dm) { dmStop(0); dm = 0; }
            if (sc) { scStop(); sc = 0; }
            if (rbar) { rbarStop(); rbar = 0; }
            if (cl) { clStop(); cl = 0; }
        }
        ilen = Read(inFh, ibuf, sizeof(ibuf)); ipos = 0;
        lastVB = VBNOW();   /* time spent reading (floppy, pipe) is not lag: no 50-frame catch-up burst after it */
        if (ilen <= 0) { ilen = 0; return -1; }
    }
    return ibuf[ipos++];
}

static WORD ms2frames(LONG ms) { WORD f = 0; for (; ms >= 20 && f < 3000; ms -= 20) f++; return f; }

/* one file: an "@supertype" first line (or SCRIPT) turns @{...} tags on; tags never reach the output */
static void doFile(UBYTE forceScript)
{
    static const char magic[] = "@supertype";
    LONG c;
    WORD i;
    ilen = ipos = 0; pblen = pbpos = 0;
    /* pbpos follows pblen while filling, so getch() reads the file, not the bytes just pushed back */
    while (pblen < (WORD)sizeof(pb) && (c = getch()) >= 0) { pb[pblen++] = (UBYTE)c; pbpos = pblen; if (c == '\n') break; }
    pbpos = 0;
    for (i = 0; magic[i] && i < pblen && (pb[i] | (pb[i] >= 'A' && pb[i] <= 'Z' ? 32 : 0)) == magic[i]; i++) ;
    script = forceScript;
    if (!magic[i] && (i == pblen || pb[i] == '\n' || pb[i] == '\r' || pb[i] == ' ')) { script = 1; pblen = 0; }
    while ((c = getch()) >= 0) {
        if (script && c == '@') {
            LONG c2 = getch();
            if (c2 == '{') {
                UBYTE name[8];
                LONG n = 0, have = 0;
                WORD k = 0;
                while ((c = getch()) >= 0 && c != '}' && c != ' ') if (k < 7) name[k++] = (UBYTE)(c | 32);
                name[k] = 0;
                while (c == ' ' && (c = getch()) >= 0) ;
                for (; c >= '0' && c <= '9'; c = getch()) { n = n * 10 + (c - '0'); have = 1; if (n > 60000) n = 60000; }
                while (c >= 0 && c != '}') c = getch();
                /* MVP: only pause; every other tag is parsed and dropped */
                if (have && name[0] == 'p' && name[1] == 'a' && name[2] == 'u' && name[3] == 's' && name[4] == 'e'
                    && !name[5] && !plain) { if (dm) dmFlush(); if (sc) scFlush(); wait(ms2frames(n)); }
                continue;
            }
            typeChar('@');
            if (c2 < 0) break;
            c = c2;
        }
        typeChar((UBYTE)c);
    }
}

/* hand the drawn picture to the follower (plan 11.7), which then owns mask. Called before p->pl is freed: the
   drawn depth is 2 only when picBlit had the planes and the window 2 or more planes (its 2-plane path).
   Memory limits (plan 11.7, measured with mask and colour table already allocated): STPC (D) 150 KB chip free
   and 100 KB largest, PCHG (B) 60 KB free; below them stock pens and no follower left resident */
static void follow(struct ConUnit *u, struct Pic *p, WORD at, WORD ax, UBYTE *mask, LONG ms, UBYTE back)
{
    struct PJob *j;
    WORD n;
    const char *why = "no memory for the follower", *cwhy = NULL;
    struct BitMap *bm = u->cu_Window->WScreen->RastPort.BitMap;
    UBYTE d2 = p->pl && u->cu_Window->RPort->BitMap->Depth >= 2;
    ULONG ch = AvailMem(MEMF_CHIP);
    if (GfxBase->LibNode.lib_Version >= 39 && !(GetBitMapAttr(bm, BMA_FLAGS) & BMF_STANDARD))
        why = "no follower on an RTG screen";   /* the follower reads planes */
    else if (p->ctab && (p->ckind != PIC_CPCHG ? ch < 150 * 1024 || AvailMem(MEMF_CHIP | MEMF_LARGEST) < 100 * 1024
                                               : ch < 60 * 1024))
        why = "low chip memory for colour, stock pens, the picture is not tracked";
    else if ((j = AllocMem(sizeof(*j), MEMF_PUBLIC | MEMF_CLEAR))) {
        j->win = u->cu_Window; j->mask = mask; j->ms = ms;
        j->x = ax; j->y = at; j->w = (WORD)p->w; j->h = (WORD)p->h; j->bpr = (WORD)p->bpr;
        j->ry = u->cu_YRSize; j->fg = p->ink; j->bg = p->paper; j->pb = p->pb;   /* picBlit's pens */
        j->depth = p->spl ? p->sdepth : d2 ? 2 : 1; j->nbase = p->nbase; j->back = back;
        j->spl = p->spl; j->spst = p->spst; j->pens = p->pens;   /* method S: the job owns them now */
        for (n = 0; n < 4; n++) j->base[n] = p->base[n];
        if (p->ctab && p->ckind != PIC_CSTPC && p->ckind != PIC_CSLINE && !d2) cwhy = "picture colour needs a 2-plane blit, stock pens";
        else if (p->ctab) { j->ctab = p->ctab; j->ckind = p->ckind; j->cw = p->cw; j->sw = p->sw; j->crun = p->crun; j->ccyc = p->ccyc; }   /* inside mask's block (PIC_CSLINE: the pens') */
        if (cwhy) { say("SuperType: "); say(cwhy); say("\n"); }
        if (!(why = fHand(j))) { p->spl = NULL; p->pens = NULL; return; }
        mask = NULL;   /* fHand freed it, with the S planes and pens */
        p->spl = NULL; p->pens = NULL;
    }
    if (mask) FreeMem(mask, ms);
    if (p->spl) { FreeMem(p->spl, p->spst * p->sdepth + 4); p->spl = NULL; }   /* untracked: no redraw, pens back */
    picPensFree(p->pens); p->pens = NULL;
    say("SuperType: "); say(why); say("\n");
}

/* an ILBM FROM file (plan 11.5): blit into the console window, else the text stream (redirected, TO, PLAIN).
   col 0 (COLOUR=NONE): stock pens, the colour chunk is not kept. back: BACKGROUND/S, handed to the follower.
   One chip block holds the mask and after it the colour table (the follower frees both by the mask); a 2-plane
   picture's planes are a second chip block, freed once blitted. No memory for either: the one-colour mask path */
static LONG ioRead(void *c, UBYTE *d, LONG n) { return Read((BPTR)c, d, n); }
static LONG ioSeek(void *c, LONG p) { return Seek((BPTR)c, p, OFFSET_BEGINNING) >= 0; }
static UBYTE *ioAlloc(LONG n) { return AllocMem(n, MEMF_PUBLIC); }
static void ioFree(UBYTE *f, LONG n) { FreeMem(f, n); }
static LONG doPicture(BPTR fh, UBYTE toFile, UBYTE col, UBYTE back)
{
    struct Pic p;
    struct ConUnit *u;
    struct TextFont *tf;
    const char *err;
    UBYTE *f, *mask = NULL;
    LONG n, fn = 0, ms = 0, mb, pls = 0, r = RETURN_OK;
    WORD at, ax;
    UBYTE deep = 0;
    rbStop();   /* no rainbow over a picture */
    if (rbar) { rbarStop(); rbar = 0; }   /* nor bars */
    clStop(); cl = 0;
    p.pl = NULL; p.spl = NULL; p.pens = NULL;
    Seek(fh, 0, OFFSET_END);
    n = Seek(fh, 0, OFFSET_BEGINNING);
    /* W218: a 256-colour console reads the file's STPS picture (method S, static pens) instead of its copper one;
       W220: any other screen seeks past STPS (picLoad), so the file's deep picture never takes memory */
    if (col && !plain && (u = cu ? cu : conUnit())) deep = picDeep(u->cu_Window);
    { struct PicIO io; io.read = ioRead; io.seek = ioSeek; io.alloc = ioAlloc; io.free = ioFree; io.ctx = (void *)fh;
      f = n < 12 ? NULL : picLoad(&io, n, deep, &fn); }
    if (!f) { say("SuperType: no memory or read error for the picture\n"); return RETURN_FAIL; }
    n = fn;
    if (!(err = picParse(f, n, &p, NULL, deep))) {
        mb = (LONG)p.bpr * p.h;
        if (p.cerr && col && !plain) { say("SuperType: colour table refused, stock pens: "); say(p.cerr); say("\n"); }
        ms = mb + (col && !plain ? p.cts : 0);
        if (!(mask = AllocMem(ms, MEMF_CHIP | MEMF_CLEAR)) && ms > mb) {
            say("SuperType: no memory for the colour table, stock pens\n");
            ms = mb; mask = AllocMem(ms, MEMF_CHIP | MEMF_CLEAR);
        }
        if (!mask) err = "no chip memory for the picture";
        else {
            if (ms > mb) p.ctab = (UWORD *)(mask + mb);
            if (p.depth == 2 && !plain) { pls = mb << 1; if (!(p.pl = AllocMem(pls, MEMF_CHIP | MEMF_CLEAR))) pls = 0; }
            err = picParse(f, n, &p, mask, deep);
            /* method S (owner 2026-12-06): a 3+ plane picture on a 16 or 256 colour screen, dithered to its pens */
            if (!err && col && !plain && (u = cu ? cu : conUnit())) picSPrep(&p, u->cu_Window);
        }
    }
    FreeMem(f, n);
    if (err) { say("SuperType: "); say(err); say("\n"); r = RETURN_ERROR; goto done; }
    if (!plain && (u = cu ? cu : conUnit()) && picBlit(u, &p, out, &at, &ax, p.ctab && p.ckind != PIC_CSLINE, u == cu ? picInk : -2)) {
        follow(u, &p, at, ax, mask, ms, back); mask = NULL; goto done;   /* p.pl freed at done */
    }
    /* the stream uses the font of the shell window: TO writes for this machine's font */
    { BPTR o = out; out = Output(); u = conUnit(); out = o; }
    tf = u && u->cu_Window->RPort->Font ? u->cu_Window->RPort->Font : GfxBase->DefaultFont;
    if (toFile) say("SuperType: TO uses this machine's font table\n");
    {
        struct PicFont pf;
        struct PicShapes *gs = NULL;
        /* 2.x+ consoles redraw their character map on CSI x/y, wiping the layered stream: one glyph per cell
           (m3-export-3x.md). Same 1.3 test as the console pens below */
        if (GfxBase->LibNode.lib_Version >= 36 && !(gs = AllocMem(sizeof(*gs), MEMF_PUBLIC))) {
            say("SuperType: no memory for the picture text\n"); r = RETURN_FAIL; goto done;
        }
        if (gs && picShapesFont(gs, tf)) picGlyphs(&p, gs, putPlain);
        else { picFont(&pf, tf); if (!picStream(&p, &pf, u ? u->cu_XROrigin : 4, u ? u->cu_YROrigin : 11, putPlain)) { say("SuperType: no memory for the picture text\n"); r = RETURN_FAIL; } }
        if (gs) FreeMem(gs, sizeof(*gs));
    }
    flush();
done:
    if (p.pl) FreeMem(p.pl, pls);
    if (p.spl) FreeMem(p.spl, p.spst * p.sdepth + 4);
    picPensFree(p.pens);
    if (mask) FreeMem(mask, ms);
    return r;
}

static LONG work(void)
{
    LONG a[A_N] = { 0 }, e[A_N] = { 0 }, r = RETURN_OK;
    struct RDArgs *rd = NULL, *rde = NULL, *src = NULL;
    struct STPort *other;
    UBYTE env[256];
    LONG n, i, colour = 1, speed = 100;
    WORD mlt;
    UBYTE **files, fol;
    struct ConUnit *bcu;
    char ans[128];
    int bdw = -1, bdBack = 0;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 33);
    if (GfxBase) stVB = (ULONG)VBeamPos();   /* below 39 the seeds below read stVB: start it somewhere new each run */
    if (GfxBase && GfxBase->LibNode.lib_Version < 39) {
        vbi.is_Node.ln_Type = NT_INTERRUPT; vbi.is_Node.ln_Name = "SuperType frames"; vbi.is_Data = (APTR)&stVB; vbi.is_Code = vbInt;
        AddIntServer(INTB_VERTB, &vbi); vbOn = 1;
    }   /* real frames, as VBCounter */
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 33);
    if (!GfxBase || !IntuitionBase) { r = RETURN_FAIL; goto close; }
    if (!v37) {   /* no ENV: default line below 37 */
        if (!oldArgs(a)) { say("SuperType: bad arguments\n"); say(usage); say(rvHelp); r = RETURN_ERROR; goto close; }
    } else {
    /* ENV:SuperType holds the default argument line, same template; the command line wins */
    if ((n = GetVar("SuperType", env, sizeof(env) - 1, 0)) > 0 && (src = AllocDosObject(DOS_RDARGS, NULL))) {
        env[n] = '\n';
        src->RDA_Source.CS_Buffer = env; src->RDA_Source.CS_Length = n + 1; src->RDA_Source.CS_CurChr = 0;
        if (!(rde = ReadArgs(tmpl, e, src))) { PrintFault(IoErr(), "SuperType: ENV:SuperType"); r = RETURN_ERROR; goto close; }
    }
    if (!(rd = ReadArgs(tmpl, a, NULL))) { PrintFault(IoErr(), "SuperType"); PutStr(usage); PutStr(rvHelp); r = RETURN_ERROR; goto close; }
    }
    for (i = 0; i < A_N; i++) if (!a[i]) a[i] = e[i];
    if (a[A_SPEED]) { speed = *(LONG *)a[A_SPEED]; if (speed < 10) speed = 10; if (speed > 2000) speed = 2000; }
    if (a[A_SEED]) { rs = (UWORD)*(LONG *)a[A_SEED]; if (!rs) rs = 1; }
    else { rs = (UWORD)VBNOW(); if (!rs) rs = 1; }
    if (GfxBase->LibNode.lib_Version < 39) colour = 0;   /* rbStart needs GetBitMapAttr, GetRGB32 */
    if (a[A_COLOUR]) {
        UBYTE ch = *(UBYTE *)a[A_COLOUR] | 32;
        if (ch == 'n') colour = 0; else if (ch != 'r') { say("SuperType: COLOUR=RAINBOW|NONE\n"); r = RETURN_ERROR; goto args; }
    }
    if (a[A_KEEP] && (keep = (UBYTE)bdWant((const char *)a[A_KEEP])) > 1) { say("SuperType: KEEP=ON|OFF\n"); r = RETURN_ERROR; goto args; }
    if (a[A_BORDER] && (bdw = bdWant((const char *)a[A_BORDER])) < 0) { say("SuperType: BORDER=ON|OFF\n"); r = RETURN_ERROR; goto args; }
    if (a[A_PRINTER] && a[A_FALL]) {   /* one page pipeline: PRINTER would win and FALLINGROWS do nothing */
        say("SuperType: PRINTER does not combine with FALLINGROWS, pick one\n"); r = RETURN_ERROR; goto args;
    }
    if (a[A_SCAN] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS])) {
        say("SuperType: SCANNER does not combine with PRINTER, FALLINGROWS or CARRIERS\n"); r = RETURN_ERROR; goto args;
    }
    /* RASTERBARS owns the overlay and the copper as these do: one effect per run */
    if (a[A_RASTER] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS])) {
        say("SuperType: RASTERBARS does not combine with PRINTER, FALLINGROWS or CARRIERS\n"); r = RETURN_ERROR; goto args;
    }
    if (a[A_COPPER] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS])) {   /* each owns the copper and the text pen */
        say("SuperType: COPPERLETTERS does not combine with PRINTER, FALLINGROWS or CARRIERS\n"); r = RETURN_ERROR; goto args;
    }
    /* BARRELROLL: the page pipeline of FALLINGROWS (barrel.c draws), so it owns the copper and the overlay too */
    if (a[A_BARREL] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS] || a[A_SCAN] || a[A_RASTER] || a[A_COPPER] || a[A_EAT])) {
        say("SuperType: BARRELROLL does not combine with other effects, pick one\n"); r = RETURN_ERROR; goto args;
    }
    /* the three own the copper too (SCANNER the page pipeline, the other two the overlay): one per run */
    if (a[A_SHATTER] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS] || a[A_SCAN] || a[A_RASTER] || a[A_COPPER])) {
        say("SuperType: SHATTER does not combine with other effects, pick one\n"); r = RETURN_ERROR; goto args;
    }
    if (!!a[A_SCAN] + !!a[A_RASTER] + !!a[A_COPPER] + !!a[A_EAT] > 1 || (a[A_EAT] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS]))) {
        say("SuperType: EAT, SCANNER, RASTERBARS and COPPERLETTERS own the copper and do not combine, pick one\n"); r = RETURN_ERROR; goto args;
    }
    /* WOBBLE: the page pipeline (dotmatrix.c pages, wobble.c draws) and the overlay, as FALLINGROWS: one per run */
    if (a[A_WOBBLE] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS] || a[A_SCAN] || a[A_RASTER] || a[A_COPPER])) {
        say("SuperType: WOBBLE does not combine with another effect, pick one\n"); r = RETURN_ERROR; goto args;
    }

    /* VECTOR: the page pipeline and the overlay, as FALLINGROWS (dotmatrix.c mode 6, vector.c draws) */
    if (a[A_VECTOR] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS] || a[A_SCAN] || a[A_RASTER] || a[A_COPPER])) {
        say("SuperType: VECTOR does not combine with PRINTER, FALLINGROWS, CARRIERS, SCANNER, RASTERBARS or COPPERLETTERS\n");
        r = RETURN_ERROR; goto args;
    }
    /* the overlay and page-pipeline modes each own the copper and the overlay plane: one per run.
       MELT clears and melts the old text first; EAT and SHATTER take that same text away themselves */
    if (!!a[A_BARREL] + !!a[A_WOBBLE] + !!a[A_SHATTER] + !!a[A_VECTOR] + !!a[A_EAT] > 1
        || (a[A_MELT] && (a[A_EAT] || a[A_SHATTER]))) {
        say("SuperType: BARRELROLL, WOBBLE, SHATTER, VECTOR and EAT do not combine, and MELT not with EAT or SHATTER, pick one\n");
        r = RETURN_ERROR; goto args;
    }
    /* SHOWREEL: the Show Reel chain of existing clips, MELT, then VECTOR for the heading, then COPPERLETTERS
       for the body (typeChar hands over); it owns the copper and the overlay for the whole run */
    if (a[A_REEL] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS] || a[A_SCAN] || a[A_RASTER] || a[A_COPPER] || a[A_PICTURE]
                      || a[A_EAT] || a[A_BARREL] || a[A_WOBBLE] || a[A_MELT] || a[A_SHATTER] || a[A_VECTOR] || a[A_CRACK])) {
        say("SuperType: SHOWREEL does not combine with other effects (BLACK and COLOUR aside), pick one\n"); r = RETURN_ERROR; goto args;
    }
    if (a[A_REEL]) { a[A_MELT] = a[A_VECTOR] = a[A_REEL]; reel = 1; }   /* the clips run through their own switches */
    /* CRACKTRO runs before the text, which then types plainly: no other effect has anything to do */
    if (a[A_CRACK] && (a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS] || a[A_SCAN] || a[A_RASTER] || a[A_COPPER] || a[A_PICTURE]
                       || a[A_EAT] || a[A_BARREL] || a[A_WOBBLE] || a[A_MELT] || a[A_SHATTER] || a[A_VECTOR])) {
        say("SuperType: CRACKTRO does not combine with other effects (BLACK and COLOUR aside), pick one\n");
        r = RETURN_ERROR; goto args;
    }

    if (a[A_REVEAL] && (rvStyle = rvFind((UBYTE *)a[A_REVEAL])) < 0) {
        say("SuperType: unknown REVEAL style\n"); say(rvHelp); rvStyle = 0; r = RETURN_ERROR; goto args;
    }

    Forbid();
    other = (struct STPort *)FindPort(PORTNAME);
    fol = !a[A_FROM] && a[A_QUIT] && fQuit();   /* QUIT also stops the picture follower */
    if (other && !a[A_FROM]) {   /* a rerun with no file controls the running copy */
        if (a[A_QUIT]) Signal(other->mp.mp_SigTask, SIGBREAKF_CTRL_C);
        else if (a[A_SPEED]) other->speed = (WORD)speed;
    }
    Permit();
    if (fol) fGone();   /* "stopping" only once the follower and its memory are gone */
    if (!a[A_FROM] && (a[A_QUIT] || (a[A_SPEED] && IsInteractive(Input())))) {
        if (other || fol) say(a[A_QUIT] ? "SuperType: stopping\n" : "SuperType: running copy updated\n");
        else { say("SuperType: not running\n"); r = RETURN_WARN; }
        goto args;
    }
    if (!a[A_FROM] && IsInteractive(Input())) { say(usage); say(rvHelp); r = RETURN_ERROR; goto args; }

    out = Output();
    if (a[A_TO] && !(out = Open((STRPTR)a[A_TO], MODE_NEWFILE))) { fault(IoErr(), (char *)a[A_TO]); r = RETURN_ERROR; goto args; }
    yield = (UBYTE)(IsInteractive(out) != 0);
    plain = a[A_PLAIN] || a[A_TO] || !yield;
    /* BORDER: vtcon's /border before any effect takes the window (the change opens a new one); a second copy leaves
       it to the first. Plain CON: does not know the packet, so nothing changes.
       shortcut: no wait for the reopen, vtcon (handler priority 5) does it before our next packet; poll the
       window's flags if a handler ever runs below the Shell */
    if (v37 && bdw >= 0 && yield && !a[A_TO] && !other && (bcu = conUnit())
        && bdNeed(bdw, (bcu->cu_Window->Flags & WFLG_BORDERLESS) != 0)
        && upterm_window_command(bdLine(bdw), ans, sizeof(ans)) == 1) bdBack = 1;
    SetSignal(0, SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_D);   /* drop a stale break before the effects start, not after: a break during a start is kept */
    if (!plain && !(stp = AllocMem(sizeof(*stp), MEMF_PUBLIC | MEMF_CLEAR))) plain = 1;
    if (stp) {
        stp->speed = (WORD)speed;
        if (!other) {   /* a second copy types too, without the copper: one owner of UCopIns */
            stp->mp.mp_Node.ln_Name = PORTNAME;
            stp->mp.mp_Node.ln_Type = NT_MSGPORT;
            stp->mp.mp_Flags = PA_IGNORE;
            stp->mp.mp_SigTask = FindTask(NULL);
            stp->mp.mp_MsgList.lh_Head = (struct Node *)&stp->mp.mp_MsgList.lh_Tail;   /* NewList is amiga.lib */
            stp->mp.mp_MsgList.lh_TailPred = (struct Node *)&stp->mp.mp_MsgList.lh_Head;
            AddPort(&stp->mp);
        }
        /* PRINTER owns the copper and the text pen: it switches the rainbow off (plan L3, last one wins) */
        /* FALLINGROWS: same page pipeline and copper ownership as PRINTER (dotmatrix.c pages, rowfall.c draws) */
        /* asked for, not colour: below V39 colour is already 0, yet COLOUR=RAINBOW still goes unheeded */
        if (a[A_PRINTER] && a[A_COLOUR] && (*(UBYTE *)a[A_COLOUR] | 32) == 'r') say("SuperType: PRINTER switches COLOUR=RAINBOW off\n");
        if (a[A_FALL] && a[A_COLOUR] && (*(UBYTE *)a[A_COLOUR] | 32) == 'r') say("SuperType: FALLINGROWS switches COLOUR=RAINBOW off\n");
        if (a[A_BARREL] && a[A_COLOUR] && colour) say("SuperType: BARRELROLL switches COLOUR=RAINBOW off\n");
        /* SCANNER: same page pipeline and copper ownership as PRINTER (dotmatrix.c beam variant) */
        if (a[A_SCAN] && a[A_COLOUR] && colour) say("SuperType: SCANNER switches COLOUR=RAINBOW off\n");
        if (a[A_SHATTER] && a[A_COLOUR] && colour) say("SuperType: SHATTER switches COLOUR=RAINBOW off\n");
        /* RASTERBARS: the overlay turns every text pen into an overlay colour, so a rainbow on the pen would not show,
           and both want UCopIns: the bars win */
        if (a[A_RASTER] && a[A_COLOUR] && colour) say("SuperType: RASTERBARS switches COLOUR=RAINBOW off\n");
        if (a[A_COPPER] && a[A_COLOUR] && colour) say("SuperType: COPPERLETTERS switches COLOUR=RAINBOW off\n");
        if (a[A_WOBBLE] && a[A_COLOUR] && colour) say("SuperType: WOBBLE switches COLOUR=RAINBOW off\n");
        /* every effect mode (COLOUR rainbow, PICTURE included) starts on a cleared Shell; plain typing does not.
           BLACK: window background and text pen by console sequence, no palette write. Stock 1.3 palette is pen 2 black,
           pen 1 white; 2.x+ is pen 1 black, pen 2 white. "ESC[>Nm" (fill pen, used by the clear) is V36+, "ESC[4Nm" the 1.3 cell pen. */
        /* MELT: the old text is grabbed before the clear and melts away after it, then the chosen mode types */
        lastVB = VBNOW();   /* the pre-text effects wait on tick() too: no 50-frame catch-up burst eating their first waits (EAT's hold) */
        mlt = a[A_MELT] && !plain && !other && (cu = conUnit()) && meltGrab(cu, rnd);
        if (a[A_BLACK] || a[A_MELT] || colour || a[A_PICTURE] || a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS] || a[A_SCAN] || a[A_RASTER] || a[A_COPPER]
            || a[A_EAT] || a[A_BARREL] || a[A_WOBBLE] || a[A_SHATTER] || a[A_VECTOR]) {
            /* RASTERBARS runs on black too (W248), during and after. Not by escape on vtcon: cells typed in a named black
               hide the bars (they show through the paper pen only), so there rbarStart's ground alone goes black */
            if ((a[A_BLACK] || (a[A_RASTER] && !isVtcon())) && !other) {
                const char *bk = GfxBase->LibNode.lib_Version < 36 ? "\033[31m\033[42m\033[>2m" : "\033[32m\033[41m\033[>1m";
                /* vtcon: pens 1 and 2 are its host's text and highlight colours, not the stock black and white (a
                   dark host gave BLACK a light paper, W241-B), so the colours are named; the cleared window keeps
                   the host's ground (vtcon's global background takes a pen number only) */
                say(isVtcon() ? "\033[38;2;255;255;255m\033[48;2;0;0;0m" : bk); rvSeen(bk); black = 1;
            }
            /* FALLINGROWS: the text pen is measured while the old text is still there (the first page falls into a blank window) */
            /* BARRELROLL, WOBBLE, VECTOR and SHATTER take it too: their overlay draws in the pen's colour (W236) */
            if ((a[A_FALL] || a[A_BARREL] || a[A_WOBBLE] || a[A_VECTOR] || a[A_SHATTER]) && (cu || (cu = conUnit()))) { tPen = prePen(); rfClick = (WORD)!!a[A_CLICK]; }
            /* COPPERLETTERS, RASTERBARS, CARRIERS, PICTURE and the COLOUR=RAINBOW copper too: after the clear a blank window has no text pen to measure (clStart, rbStart, sprites.c, picBlit take this one) */
            if ((a[A_COPPER] || a[A_RASTER] || a[A_CARRIERS] || colour || a[A_PICTURE]) && (cu || (cu = conUnit()))) { tPen = prePen(); if (!black) picInk = tPen; }
            if (!a[A_EAT] && !a[A_SHATTER] && (!a[A_CRACK] || a[A_BLACK])) say(ST_CLS);   /* EAT and SHATTER take the text on screen away and clear after;
                CRACKTRO draws nothing in the Shell until its screen closes, then types plainly: the old text stays (BLACK still needs the clear) */
        }
        if (mlt) meltRun(fxWait);
        if (a[A_VECTOR] && a[A_COLOUR] && colour) say("SuperType: VECTOR switches COLOUR=RAINBOW off\n");
        if ((colour || a[A_PRINTER] || a[A_FALL] || a[A_CARRIERS] || a[A_SCAN] || a[A_RASTER] || a[A_COPPER] || a[A_EAT] || a[A_BARREL] || a[A_WOBBLE] || a[A_SHATTER] || a[A_VECTOR])
            && !other && !a[A_CRACK]) rbStart((WORD)(a[A_BARREL] || a[A_WOBBLE] || a[A_SHATTER] || a[A_VECTOR] || a[A_SCAN] || a[A_CARRIERS]));
        /* SCANNER soft too: COLOUR=RAINBOW (the default) measures vtcon's text pen, 223 on an 8-plane screen, and a pen
           past 31 failed this gate, so dmStart never ran and the page typed plainly (owner laced 640x512x8); beam() banks it */
        if ((a[A_PRINTER] || a[A_FALL] || a[A_SCAN] || a[A_BARREL] || a[A_WOBBLE] || a[A_SHATTER] || a[A_VECTOR]) && rb) {
            rb = 0; dm = (UBYTE)dmStart(cu, out, fxWait, a[A_PRINTER] ? 0 : a[A_FALL] ? 1 : a[A_BARREL] ? 3 : a[A_WOBBLE] ? 4 : a[A_SHATTER] ? 5 : a[A_VECTOR] ? 6 : 2,
                            a[A_PRINTER] || a[A_SCAN] ? -1 : tPen);   /* PRINTER, SCANNER: the unit's pens as before (W236 scope) */
        }
        /* CARRIERS owns sprites 1-7; the rainbow list (rbCopper) colours them too, below V39 or COLOUR=NONE sprites.c
           sets them to the pen's colour and the text stays plain */
        else if (a[A_CARRIERS] && rb) { rb = (WORD)colour; sc = carried = (UBYTE)scStart(cu, out, fxWait, rb); }
        else if (a[A_RASTER] && rb) { rb = 0; rbar = (UBYTE)rbarStart(cu); }   /* owns the copper, text typed as usual */
        else if (a[A_COPPER] && rb) { rb = 0; cl = (UBYTE)clStart(cu); }   /* owns the copper; the text pen stays */
        else if (a[A_EAT] && rb) { rb = 0; eatRun(cu, out, fxWait); }   /* eats the old text, clears, then plain typing */
        /* REVEAL: the typist's part only. reveal.c shows whole pages through the console, the rainbow, RASTERBARS
           and COPPERLETTERS keep the copper. The modes with their own page or sprite show keep it (dm, sc set), SHOWREEL too */
        if (rvStyle && !dm && !sc && !a[A_CRACK] && !reel && (cu || (cu = conUnit()))) {
            /* the chipset styles (dotmatrix.c chipRun) own the copper while a page appears: no rainbow under them */
            /* only when chipRun will take the copper (dmStart's test): the plain fallback keeps the rainbow */
            if (rvStyle >= RV_CHIP && rb && dmChip(cu) && !vp->UCopIns) {
                if (a[A_COLOUR]) say("SuperType: a chipset REVEAL switches COLOUR=RAINBOW off\n");
                rbStop();
            }
            dm = (UBYTE)dmStart(cu, out, fxWait, 7, -1);
        }
        if (reel && !dm && !plain && !other && cu && !cl) cl = (UBYTE)clStart(cu);   /* SHOWREEL without Vector Text here: Copper Letters for all */
    }
    lastVB = VBNOW();
    /* CRACKTRO: the intro on its own screen first, then the text plainly (and the break, if Control-C ended it)
       shortcut: only with FROM, piped text has no file to preview; it types plainly */
    if (a[A_CRACK] && stp && !other && a[A_FROM] && *(UBYTE **)a[A_FROM]) {
        if (ctRun(*(UBYTE **)a[A_FROM]) > 0) fxBroke = skip = 1;
        plain = 1; lastVB = VBNOW();
    }

    if (rb && !rbLate && !sc && !dm && GfxBase->LibNode.lib_Version >= 39) rbSwap();
    files = (UBYTE **)a[A_FROM];
    if (!files) { inFh = Input(); doFile((UBYTE)(a[A_SCRIPT] != 0)); }
    else for (; *files && !broke; files++) {
        if (!(inFh = Open(*files, MODE_OLDFILE))) { flush(); fault(IoErr(), (char *)*files); r = RETURN_ERROR; break; }
        flush();
        if ((n = Read(inFh, ibuf, 12)) == 12 && picIsIlbm(ibuf, n)) { i = doPicture(inFh, (UBYTE)(a[A_TO] != 0), (UBYTE)!(a[A_COLOUR] && (*(UBYTE *)a[A_COLOUR] | 32) == 'n'), (UBYTE)(a[A_BACK] != 0)); if (i > r) r = i; }
        else if (a[A_PICTURE]) { say("SuperType: not an ILBM picture\n"); r = RETURN_ERROR; }
        else { Seek(inFh, 0, OFFSET_BEGINNING); doFile((UBYTE)(a[A_SCRIPT] != 0)); }
        Close(inFh);
    }
    if (dm) { dmStop(broke); dm = 0; }
    if (sc) { scStop(); sc = 0; }
    flush();
    /* default: the effect stays until the user ends it; ONCE, no interactive Input() (a pipe) or a script ends it with
       the text. A command in an Execute or NewCLI FROM script gets the console as Input() (interactive), so the script
       is told by the CLI reading another stream than its console: KS 1.3 rig 34 held for ever with no one to press.
       FALLINGROWS ends by itself once its rows have landed (owner W244); SHOWREEL never plays it */
    if (!a[A_ONCE] && !broke && !skip && (cl || rbar) && IsInteractive(Input()) && !inScript()) holdUser();
    if (rbar && !broke && !skip) {   /* hold one second, then fade the bars out over 40 frames */
        wait(50);
        while (rbarFade() > 0 && !broke && !skip) wait(1);
    }
    if (rbar) { rbarStop(); rbar = 0; }
    /* a kept band is in the text pen, so there it colours the frame too: only when KEEP=ON asks for it */
    if (rbInk && a[A_KEEP] && keep && !broke && !skip) rbBack();
    if (rb && !rbInk && keep && !broke && !skip && !rbLate && rbKeep()) rb = 0;   /* KEEP: the follower shows it now, no fade */
    if ((rb || cl) && !broke && !skip) {   /* hold, then fade the rows back to the stock pen */
        wait(25);
        for (fade = 1; fade <= 32 && !broke && !skip; fade++) wait(1);
    }
    rbStop();
    clStop(); cl = 0;
    /* BLACK keeps its pens after exit: "ESC[>0m" made the console repaint every empty cell in pen 0, leaving only
       the typed cells black (W247). The Shell stays white on black until reset (ESC c, NEWSHELL); no palette touched. */
    if (bdBack) upterm_window_command(bdLine(!bdw), ans, sizeof(ans));   /* the border as it was, Control-C too */
    if (stp) {
        if (!other) { Forbid(); RemPort(&stp->mp); Permit(); }
        FreeMem(stp, sizeof(*stp));
    }
    if (a[A_TO]) Close(out);
    if (fxBroke) broke = 1;
    if (broke) { fault(ERROR_BREAK, NULL); r = RETURN_WARN; }
args:
    if (rd) FreeArgs(rd);
close:
    if (vbOn) { RemIntServer(INTB_VERTB, &vbi); vbOn = 0; }
    if (rde) FreeArgs(rde);
    if (src) FreeDosObject(DOS_RDARGS, src);
    if (CyberGfxBase) CloseLibrary(CyberGfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    return r;
}
