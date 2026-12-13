/* cracktro.c -- Cracktro Takeover (CRACKTRO/S), plan line 147, draft supertype-drafts/effects.js
 * 'cracktro'. An own low-res screen (2 planes, own copper list) slides up over the Workbench, shows a starfield,
 * copper bars, a rainbow logo and a sine scroller carrying the start of the file, slides away and closes; the
 * caller then types the text plainly into the Shell. Nothing on the Workbench screen is touched.
 *
 * Colours: 0 background (copper bars, dark blue gradient), 1 stars and the note (plane 0), 2 the logo (plane 1,
 * rainbow per line), 3 the scroller (both planes, yellow to red per line).
 * Double buffered in one bitmap of 2H lines: RasInfo->RyOffset flips between 0 and H; the hidden half is drawn.
 * Only V33 calls; integer maths only (shifts and 16-bit products: vlink links no divide helpers).
 * The draft is hires 640 wide; here lores 320, so the scales are halved (logo 3x4, scroller 2x3 font pixels).
 * shortcut: the copper list is rebuilt and RethinkDisplay'd every frame (as rbCopper); in-place pokes if a 68000
 *   cannot keep up (plan 5.4). The frame clock advances by real frames (1..4), so a slow frame skips ahead.
 */
#ifndef CT_HOST
#include <exec/exec.h>
#include <dos/dos.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include "vbcount.h"
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/view.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#endif
#include "rasterbars.h"
#include "cracktro.h"

WORD ctStar(WORD x, WORD s, WORD w) { x -= s; if (x < 0) x += w; return x; }

WORD ctCharX(WORD i, WORD f, WORD w) { return (WORD)(w + (i << 4) - (f << 2)); }

/* draft: mid + 30 * sin(x * 0.022 + f * 0.09); 16384 is one turn, so 57 and 235 are those rates */
WORD ctCharY(WORD x, WORD f, WORD mid) { return rbCentre((UWORD)((UWORD)x * 57u + (UWORD)f * 235u), 0, mid, 30); }

/* h * d * d / 1296 as 16-bit products: 809 / 2^20 is 1 / 1296.1 */
WORD ctEase(WORD d, WORD h)
{
    WORD q = (WORD)(((LONG)(WORD)(d * d) * h) >> 4);
    return (WORD)(((LONG)q * 809) >> 16);
}

WORD ctMsg(UBYTE *d, WORD max, const UBYTE *name, const UBYTE *s, LONG n)
{
    static const char pre[] = "   SUPER TYPE PRESENTS ", mid[] = " ... ", post[] = "   ";
    const UBYTE *parts[4];
    LONG lens[4], i;
    WORD k, o = 0;
    UBYTE c;
    parts[0] = (const UBYTE *)pre; lens[0] = sizeof(pre) - 1;
    parts[1] = name; for (lens[1] = 0; name[lens[1]]; lens[1]++) ;
    parts[2] = (const UBYTE *)mid; lens[2] = sizeof(mid) - 1;
    parts[3] = s; lens[3] = n;
    for (k = 0; k < 4; k++)
        for (i = 0; i < lens[k] && o < max - (WORD)sizeof(post); i++) {
            c = parts[k][i];
            if (c == '\n' || c == '\r' || c == '\t') c = ' ';
            if (c >= 'a' && c <= 'z') c -= 32;
            if (c >= 32 && c <= 126) d[o++] = c;
        }
    for (k = 0; post[k]; k++) d[o++] = (UBYTE)post[k];
    return o;
}

#ifndef CT_HOST
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;
ULONG hue(WORD p);                     /* supertype.c: the rainbow wheel, 192 steps a turn */
ULONG mix(ULONG a, ULONG b, WORD t);   /* supertype.c: a to b by t / 256 */
UWORD narrow(ULONG c);                 /* rasterbars.c: 24-bit to 12-bit colour */
WORD rnd(WORD n);                      /* supertype.c: 0..n-1, SEED-driven */

#define W 320
#define NS 70
#define CHIP 60000L                    /* two 20 KB planes, copper lists, Intuition's screen */
#define ROW(y) (((LONG)(y) << 5) + ((LONG)(y) << 3))   /* y * 40 bytes */
#define LOGOY 36
#define SLIDE 36

static UBYTE gl[96][8], raw[200], msg[300];
static UWORD ex2[256];
static ULONG ex3[256];
static WORD sx[NS], sy[NS], ss[NS], so[2][NS];
static UBYTE sm[2][NS];
static struct BitMap bm;
static WORD H;
static const ULONG barc[3] = { 0xff3030, 0xffcc00, 0x30a0ff };

/* the console font's glyphs, 8x8 (sprites.c glyph pattern), and bit-doubling and -tripling tables */
static void font(void)
{
    struct TextFont *tf = GfxBase->DefaultFont;
    WORD c, r, b, ch, rows = tf->tf_YSize < 8 ? tf->tf_YSize : 8;
    ULONG loc;
    for (c = 0; c < 96; c++) {
        ch = c + 32;
        if (ch < tf->tf_LoChar || ch > tf->tf_HiChar) ch = tf->tf_HiChar + 1;   /* the font's default glyph */
        loc = ((ULONG *)tf->tf_CharLoc)[ch - tf->tf_LoChar];
        for (r = 0; r < rows; r++) {
            UWORD off = (UWORD)(loc >> 16), n = (UWORD)loc;
            UBYTE v = 0, *p = (UBYTE *)tf->tf_CharData + r * tf->tf_Modulo;
            for (b = 0; b < (WORD)n && b < 8; b++, off++) if (p[off >> 3] & (0x80 >> (off & 7))) v |= 0x80 >> b;
            gl[c][r] = v;
        }
    }
    for (c = 0; c < 256; c++) {
        UWORD e2 = 0;
        ULONG e3 = 0;
        for (b = 0; b < 8; b++) if (c & (0x80 >> b)) { e2 |= 0xc000 >> (b << 1); e3 |= 0xe00000UL >> (b * 3); }
        ex2[c] = e2; ex3[c] = e3;
    }
}

/* OR w (left-aligned at bit 31) into row at pixel x, clipped to the 40 bytes */
static void put(UBYTE *row, WORD x, ULONG w)
{
    WORD b = x >> 3, i;
    w >>= x & 7;
    for (i = 0; i < 4; i++, b++, w <<= 8) if (b >= 0 && b < 40) row[b] |= (UBYTE)(w >> 24);
}

/* character c at x, y of buffer base line bl, kx 1..3 wide and ky tall per font pixel, into planes pl (bit mask) */
static void chr(WORD bl, WORD pl, UBYTE c, WORD x, WORD y, WORD kx, WORD ky)
{
    WORD r, j, yy;
    ULONG w;
    UBYTE *g;
    if (c < 32 || c > 127) c = 32;
    g = gl[c - 32];
    for (r = 0, yy = y; r < 8; r++)
        for (j = 0; j < ky; j++, yy++) {
            if (!g[r] || yy < 0 || yy >= H) continue;
            w = kx == 3 ? ex3[g[r]] << 8 : kx == 2 ? (ULONG)ex2[g[r]] << 16 : (ULONG)g[r] << 24;
            if (pl & 1) put(bm.Planes[0] + ROW(bl + yy), x, w);
            if (pl & 2) put(bm.Planes[1] + ROW(bl + yy), x, w);
        }
}

/* the frame's copper list: bars and gradient on colour 0, rainbow on 2, yellow to red on 3
   shortcut: a change every second line (H / 2 waits); per line if a sharper bar is wanted */
static struct UCopList *cop(UWORD f)
{
    struct UCopList *u;
    WORD y, k, d, c[3], t;
    ULONG bg;
    if (!(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) return NULL;
    UCopperListInit(u, (H >> 1) * 4 + 4);
    for (k = 0; k < 3; k++) c[k] = rbCentre((UWORD)(f * 81u), k, 60, 30);
    for (y = 0; y < H; y += 2) {
        bg = mix(0x000044, 0, y > 256 ? 256 : y);
        for (k = 0; k < 3; k++) {
            d = y - c[k]; if (d < 0) d = -d;
            if (d < 8) bg = d < 2 ? mix(barc[k], 0xffffff, 128) : mix(bg, barc[k], 256 - (d << 5));
        }
        t = y < 120 ? 0 : (y - 120) * 3; if (t > 256) t = 256;
        CWAIT(u, y, 0);
        CMOVE(u, *(UWORD *)0xdff180, narrow(bg));
        CMOVE(u, *(UWORD *)0xdff184, narrow(mix(hue((WORD)(y * 3 + (f << 1))), 0xffffff, 77)));
        CMOVE(u, *(UWORD *)0xdff186, narrow(mix(0xffff44, 0xff3300, t)));
    }
    CEND(u);
    return u;
}

static void freeList(struct UCopList *u) { if (u) { FreeCopList(u->FirstCopList); FreeMem(u, sizeof(*u)); } }

WORD ctRun(const UBYTE *name)
{
    static const UWORD pal[4] = { 0x004, 0xbbb, 0xf3f, 0xff4 };
    static const char logo[] = "SUPER TYPE", note[] = "Control-C returns to the Shell";
    struct NewScreen ns;
    struct Screen *scr = NULL, *fs = IntuitionBase->FirstScreen;
    struct UCopList *u, *old = NULL;
    BPTR fh;
    LONG n = 0, o;
    ULONG v, last;
    WORD len, i, p, buf = 0, bl, top, T, brk = 0, d = 1, mid, x, s, g;
    UBYTE m;

    /* the intro needs native planes on show: an RTG Workbench in front means plain typing */
    if (fs && GfxBase->LibNode.lib_Version >= 39 && !(GetBitMapAttr(fs->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD))
        return -1;
    if (AvailMem(MEMF_CHIP) < CHIP) return -1;
    if ((fh = Open((STRPTR)name, MODE_OLDFILE))) { n = Read(fh, raw, sizeof(raw)); Close(fh); }
    if (n < 0) n = 0;
    len = ctMsg(msg, sizeof(msg), name, raw, n);

    H = (GfxBase->DisplayFlags & PAL) ? 256 : 200;
    mid = (H >> 1) + 20;
    InitBitMap(&bm, 2, W, H << 1);
    bm.Planes[0] = (PLANEPTR)AllocRaster(W, H << 1);
    bm.Planes[1] = (PLANEPTR)AllocRaster(W, H << 1);
    if (!bm.Planes[0] || !bm.Planes[1]) goto planes;
    for (p = 0; p < 2; p++) BltClear(bm.Planes[p], ROW(H << 1), 1);
    font();
    for (i = 0; note[i]; i++) { chr(0, 1, (UBYTE)note[i], 40 + (i << 3), H - 14, 1, 1); chr(H, 1, (UBYTE)note[i], 40 + (i << 3), H - 14, 1, 1); }
    for (i = 0; i < NS; i++) { sx[i] = rnd(W); sy[i] = rnd(H - 18); ss[i] = 1 + rnd(3); so[0][i] = so[1][i] = -1; }

    ns.LeftEdge = 0; ns.TopEdge = H - 2; ns.Width = W; ns.Height = H; ns.Depth = 2;
    ns.DetailPen = 0; ns.BlockPen = 1; ns.ViewModes = 0; ns.Type = CUSTOMSCREEN | CUSTOMBITMAP | SCREENQUIET;
    ns.Font = NULL; ns.DefaultTitle = NULL; ns.Gadgets = NULL; ns.CustomBitMap = &bm;
    if (!(scr = OpenScreen(&ns))) goto planes;
    LoadRGB4(&scr->ViewPort, (UWORD *)pal, 4);

    T = (WORD)((((LONG)len << 4) + W + 3) >> 2) + 20;   /* frames until the last character has left, plus a rest */
    last = VBNOW();
    for (g = 0; g < T + 2 * SLIDE; ) {
        if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) { brk = 1; break; }
        buf ^= 1; bl = buf ? H : 0;   /* draw the hidden half */
        for (p = 0; p < 2; p++) BltClear(bm.Planes[p] + ROW(bl + LOGOY - 2), ROW(mid + 56 - LOGOY + 2), 1);
        for (i = 0; i < NS; i++) {
            if (so[buf][i] >= 0) bm.Planes[0][so[buf][i]] &= (UBYTE)~sm[buf][i];
            sx[i] = ctStar(sx[i], (WORD)(ss[i] * d), W);
            if (sy[i] >= LOGOY - 2 && sy[i] < LOGOY + 34) { so[buf][i] = -1; continue; }   /* not through the logo */
            o = ROW(bl + sy[i]) + (sx[i] >> 3); m = (UBYTE)(0x80 >> (sx[i] & 7));
            bm.Planes[0][o] |= m; so[buf][i] = (WORD)o; sm[buf][i] = m;
        }
        x = rbCentre((UWORD)((UWORD)g * 130u), 0, 40, 24);
        for (i = 0; logo[i]; i++) chr(bl, 2, (UBYTE)logo[i], x + i * 24, LOGOY, 3, 4);
        s = g - SLIDE;   /* the scroller starts when the screen is up */
        i = (WORD)(((s << 2) - W) >> 4); if (i < 0) i = 0;
        for (; i < len && (x = ctCharX(i, s, W)) < W; i++)
            if (x > -16) chr(bl, 3, msg[i], x, ctCharY(x, g, mid), 2, 3);

        top = g < SLIDE ? ctEase(SLIDE - g, H) : g >= T + SLIDE ? ctEase(g - T - SLIDE > SLIDE ? SLIDE : g - T - SLIDE, H) : 0;
        u = cop((UWORD)g);
        if (u) { Forbid(); scr->ViewPort.UCopIns = u; Permit(); }
        scr->ViewPort.RasInfo->RyOffset = bl;
        if (top != scr->TopEdge) MoveScreen(scr, 0, top - scr->TopEdge);   /* Intuition may clamp: read it back */
        MakeScreen(scr);
        RethinkDisplay();
        if (u) { freeList(old); old = u; }
        WaitTOF();
        v = VBNOW();
        d = (WORD)(v - last < 1 ? 1 : v - last > 4 ? 4 : v - last);
        last = v;
        g += d;
    }
    CloseScreen(scr);   /* FreeVPortCopLists frees the installed list (old) with the screen */
planes:
    for (p = 0; p < 2; p++) if (bm.Planes[p]) { FreeRaster(bm.Planes[p], W, H << 1); bm.Planes[p] = NULL; }
    return scr ? brk : -1;
}
#endif
