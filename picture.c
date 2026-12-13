/* picture.c -- the picture command, one colour (plan 11.5, M3).
 *  - ILBM reader: a hand-written chunk walker (BMHD, BODY raw or ByteRun1, odd chunks padded, the FORM size
 *    from the file); every plane is ORed into one mask, so any colour but 0 is a set pixel; CMAP (pens 0-3),
 *    PCHG (option B) and STPC (option D) read into one colour table (plan 11.4, docs/picture-chunks.md),
 *    each colour chunk checked against its own length and the file: a bad one is refused, the stock pens stay;
 *    a 2-plane picture also keeps its two planes for the 2-plane blit;
 *  - console window: newlines scroll room for the picture, then one BltTemplate draws the mask above the cursor
 *    in the text pen on the background pen (JAM2), so the window pixels equal the mask;
 *    a 2-plane picture with its planes kept goes by BltBitMapRastPort instead (pixel value = pen, stock pens);
 *    with a colour table the left edge moves right to the screen's copper grid (beam position, display offset counted);
 *  - anywhere else (redirected, PLAIN, TO): a console text stream, one picture pixel = 2 screen pixels. Each
 *    picture row is printed one pixel lower (CSI y top offset), so only the top row of each glyph survives; a
 *    cell of 4 picture pixels is drawn by the font char whose top row is those 4 pixels doubled (the live font
 *    table). A row with a cell no glyph can draw uses the spaces method: band clear, then inverse-space runs at
 *    pixel left offsets. Cells that already show the right top row (an earlier band covers them) are skipped.
 * No divide anywhere: there is no C library for the helpers.
 */
#ifdef PIC_HOST
typedef unsigned char UBYTE; typedef unsigned short UWORD; typedef short WORD;
typedef int LONG; typedef unsigned int ULONG;
#ifndef NULL
#define NULL ((void *)0)
#endif
#else
#include <exec/exec.h>
#include <dos/dos.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <graphics/gfxbase.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <intuition/intuitionbase.h>
#include "piccopper.h"
#include "rowfall.h"
#endif
#include "picture.h"

#define MAXW 1024
#define CELLS (MAXW / 4)

static ULONG be32(const UBYTE *b) { return ((ULONG)b[0] << 24) | ((ULONG)b[1] << 16) | ((ULONG)b[2] << 8) | b[3]; }

WORD picIsIlbm(const UBYTE *b, LONG n)
{
    return n >= 12 && be32(b) == 0x464f524d && be32(b + 8) == 0x494c424d;   /* FORM....ILBM */
}

/* n bytes of one plane row: ORed into d, stored to d2 (either NULL skips); NULL when the BODY ends early or a run
   crosses the row */
static const UBYTE *unpack(const UBYTE *s, const UBYTE *se, UBYTE *d, UBYTE *d2, UWORD n, UBYTE comp)
{
    UWORD i = 0, k;
    while (i < n) {
        WORD c;
        if (s >= se) return NULL;
        if (!comp) { if (d) d[i] |= *s; if (d2) d2[i] = *s; s++; i++; continue; }
        c = (WORD)(signed char)*s++;
        if (c >= 0) {
            for (k = (UWORD)c + 1; k; k--, i++) { if (s >= se || i >= n) return NULL; if (d) d[i] |= *s; if (d2) d2[i] = *s; s++; }
        } else if (c != -128) {
            UBYTE v;
            if (s >= se) return NULL;
            v = *s++;
            for (k = (UWORD)(1 - c); k; k--, i++) { if (i >= n) return NULL; if (d) d[i] |= v; if (d2) d2[i] = v; }
        }
    }
    return s;
}

static UWORD be16(const UBYTE *b) { return (UWORD)(b[0] << 8 | b[1]); }
static void padOff(UBYTE *row, UWORD w, UWORD rowb) { for (; w < (UWORD)(rowb << 3); w++) row[w >> 3] &= (UBYTE)~(0x80 >> (w & 7)); }

/* PCHG (standard, uncompressed, 12-bit, small changes only) of len bytes: checked whole, every list inside len and
   the lists ending exactly at len; tab NULL checks only, else h rows of cw pens 1..cw from p->base */
static const char *pchg(const struct Pic *p, const UBYTE *d, ULONG len, UWORD *tab)
{
    UWORD cnt, mn, mx, y, k, nm, st[3], cw = p->cw;
    ULONG o, seen = 0;
    if (len < 18) return "PCHG too short";
    cnt = be16(d + 6); mn = be16(d + 8); mx = be16(d + 10);
    if (be16(d) || (be16(d + 2) & 3) != 1 || be16(d + 4)) return "PCHG not uncompressed 12-bit from line 0";
    if (!cnt || cnt > p->h || mn < 1 || mx > cw || mn > mx) return "PCHG lines or pens out of range";
    if (p->nbase <= cw) return "PCHG without CMAP";
    nm = (UWORD)((cnt + 31) >> 5);
    o = 18 + ((ULONG)nm << 2);
    if (o > len) return "PCHG too short";
    for (k = 0; k < cw; k++) st[k] = p->base[k + 1];
    for (y = 0; y < p->h; y++) {
        if (y < cnt && (be32(d + 18 + ((y >> 5) << 2)) & (0x80000000UL >> (y & 31)))) {
            UWORD n;
            if (o + 2 > len) return "PCHG too short";
            n = d[o];
            if (d[o + 1]) return "PCHG 32-bit changes not supported";
            o += 2;
            if (o + ((ULONG)n << 1) > len) return "PCHG too short";
            for (; n; n--, o += 2, seen++) {
                UWORD v = be16(d + o), pen = (UWORD)(v >> 12);
                if (pen < mn || pen > mx) return "PCHG pen out of range";
                st[pen - 1] = (UWORD)(v & 0xfff);
            }
        }
        if (tab) for (k = 0; k < cw; k++) *tab++ = st[k];
    }
    if (o != len) return "PCHG size does not match its lists";
    if (seen != be32(d + 14)) return "PCHG change count does not match";
    return NULL;
}

/* STPC (private) of len bytes: header and size checked; tab NULL checks only, else copies the words.
   Version 1 (1 plane): one ink word per strip. Version 2 (2 planes, method C): per line the run words (crun's pens)
   then one word per strip for pen cyc[k % n]; every pen 0..3 is in the run or the cycle, cyc[0] not in the run */
static const char *stpc(struct Pic *p, const UBYTE *d, ULONG len, UWORD *tab)
{
    UWORD slots, sw, i, v, run, cyc, cw, seen;
    ULONG n, k;
    if (len < 16) return "STPC too short";
    slots = be16(d + 8); sw = be16(d + 10); v = be16(d); run = be16(d + 12); cyc = be16(d + 14);
    if ((v != 1 && v != 2) || !(be16(d + 2) & 1) || be16(d + 4) || be16(d + 6) != p->h || (v == 1 && run != 1))
        return "STPC header not version 1 or 2, 12-bit, all lines";
    if (!slots || !sw || slots > p->w || (ULONG)slots * sw != p->w) return "STPC strips do not cover the width";
    cw = slots;
    if (v == 2) {
        if (run > 15 || !(cyc & 15) || (cyc & 15) > 3) return "STPC version 2 pens out of range";
        for (seen = run, k = 0; k < (cyc & 15); k++) seen |= (UWORD)(1 << ((cyc >> (4 + 4 * k)) & 15));
        if (seen != 15 || cyc >> ((cyc & 15) * 4 + 4) || (run >> ((cyc >> 4) & 15) & 1)) return "STPC version 2 pens out of range";
        for (k = 0; k < 4; k++) cw += (UWORD)(run >> k & 1);
    }
    n = (ULONG)p->h * cw;
    if (len != 16 + (n << 1)) return "STPC size does not match its table";
    for (k = 0, d += 16; k < n; k++, d += 2) {
        i = be16(d);
        if (i > 0xfff) return "STPC colour word above 12 bits";
        if (tab) *tab++ = i;
    }
    p->cw = cw; p->sw = sw; p->crun = v == 2 ? run : 0; p->ccyc = v == 2 ? cyc : 0;
    return NULL;
}

/* W220: reads an ILBM chunk by chunk through io. A shallow screen (deep 0) seeks past the STPS chunk, so the 164 KB
   deep picture never takes memory; every other chunk is kept and picParse (unchanged) sees the file without STPS.
   n = the file's size; returns the buffer from io->alloc (n - skipped bytes, *got), NULL on no memory or a short read */
UBYTE *picLoad(const struct PicIO *io, LONG n, UBYTE deep, LONG *got)
{
    UBYTE h[8], *f;
    LONG pos = 12, off = n, sz = 0, len;
    while (!deep && pos + 8 <= n) {
        if (!io->seek(io->ctx, pos) || io->read(io->ctx, h, 8) != 8) return NULL;
        len = (LONG)be32(h + 4);
        if (len < 0 || len > n - pos - 8) len = n - pos - 8;   /* truncated: clip like picParse */
        if (be32(h) == 0x53545053) { off = pos; sz = 8 + len + (len & 1); if (sz > n - pos) sz = n - pos; break; }
        pos += 8 + len + (len & 1);
    }
    if (!(f = io->alloc(n - sz))) return NULL;
    *got = n - sz;
    if (!io->seek(io->ctx, 0) || io->read(io->ctx, f, off) != off) { io->free(f, n - sz); return NULL; }
    if (sz && (!io->seek(io->ctx, off + sz) || io->read(io->ctx, f + off, n - off - sz) != n - off - sz)) { io->free(f, n - sz); return NULL; }
    return f;
}

const char *picParse(const UBYTE *f, LONG n, struct Pic *p, UBYTE *mask, UBYTE deep)
{
    const UBYTE *q, *end, *bm = NULL, *body = NULL, *cm = NULL, *pc = NULL, *sc = NULL, *ss = NULL;
    ULONG len, blen = 0, cml = 0, pcl = 0, scl = 0, ssl = 0, ps;
    UWORD y, pl, planes, rowb, k;
    UBYTE *p0 = NULL, *p1 = NULL, cut = 0, comp, mp;
    if (!picIsIlbm(f, n)) return "not an ILBM picture";
    len = be32(f + 4);
    end = f + (len + 8 < (ULONG)n ? len + 8 : (ULONG)n);
    for (q = f + 12; end - q >= 8; q += 8 + len + (len & 1)) {
        ULONG t = be32(q);
        len = be32(q + 4);
        if (len > (ULONG)(end - q - 8)) {   /* truncated: use what is there, a colour chunk is refused */
            len = (ULONG)(end - q - 8);
            if (t == 0x50434847 || t == 0x53545043) cut = 1;
        }
        if (t == 0x424d4844 && len >= 20) bm = q + 8;                  /* BMHD */
        else if (t == 0x424f4459) { body = q + 8; blen = len; }        /* BODY */
        else if (t == 0x434d4150) { cm = q + 8; cml = len; }           /* CMAP */
        else if (t == 0x50434847) { pc = q + 8; pcl = len; }           /* PCHG */
        else if (t == 0x53545043) { sc = q + 8; scl = len; }           /* STPC */
        else if (t == 0x53545053) { ss = q + 8; ssl = len; }           /* STPS */
    }
    if (!bm || !body) return "ILBM without BMHD or BODY";
    p->w = (UWORD)(bm[0] << 8 | bm[1]); p->h = (UWORD)(bm[2] << 8 | bm[3]);
    planes = bm[8]; comp = bm[10]; mp = (UBYTE)(bm[9] == 1);
    if (!p->w || !p->h || p->w > MAXW || !planes || planes > 8) return "ILBM size not supported";
    if (comp > 1) return "ILBM compression not supported";
    p->bpr = (UWORD)(((p->w + 15) >> 4) << 1);
    /* deep (a 256-colour screen, W218): the STPS chunk stands in for BMHD's planes, CMAP and BODY, no colour chunk,
       so picSPrep takes method S. A bad STPS is skipped: the file's own picture stays */
    if (deep && ss && ssl >= 8 && be16(ss) == 1 && be16(ss + 2) >= 3 && be16(ss + 2) <= 8 && be16(ss + 4) >= 1
        && be16(ss + 4) <= 256 && be16(ss + 6) == 0) {
        ULONG cl = (ULONG)be16(ss + 4) * 3, at = 8 + cl + (cl & 1);
        if (ssl == at + (ULONG)p->h * p->bpr * be16(ss + 2)) {
            planes = be16(ss + 2); comp = 0; mp = 0;
            cm = ss + 8; cml = cl; body = ss + at; blen = ssl - at; pc = sc = NULL;
        }
    }
    p->mask = mask;
    p->depth = (UBYTE)planes;
    p->cm = cm; p->body = body; p->blen = blen; p->comp = comp; p->mplane = mp;
    for (p->ncm = 0; p->ncm < 256 && (ULONG)(p->ncm + 1) * 3 <= cml; p->ncm++) ;   /* no divide */
    if (!mask) { p->spl = NULL; p->pens = NULL; p->sdepth = 0; p->spst = 0; }
    p->nbase = (UBYTE)(cml >= 12 ? 4 : cml >= 9 ? 3 : cml >= 6 ? 2 : cml >= 3 ? 1 : 0);   /* no divide */
    for (k = 0; k < p->nbase; k++) p->base[k] = (UWORD)((cm[3 * k] >> 4) << 8 | (cm[3 * k + 1] >> 4) << 4 | cm[3 * k + 2] >> 4);
    if (!mask) { p->pl = NULL; p->ctab = NULL; }
    /* the colour chunk: STPC with one plane, PCHG with one or two; anything else keeps the stock pens */
    p->ckind = PIC_CNONE; p->cw = p->sw = 0; p->cts = 0; p->cerr = NULL;
    if (pc || sc) {
        if (cut) p->cerr = "colour chunk runs past the file end";
        else if (planes > 2) p->cerr = "colour needs 1 or 2 planes";
        else if (sc && (scl < 2 || be16(sc) != 2) && planes == 1) { if (!(p->cerr = stpc(p, sc, scl, NULL))) p->ckind = PIC_CSTPC; }
        else if (sc && scl >= 2 && be16(sc) == 2 && planes == 2) { if (!(p->cerr = stpc(p, sc, scl, NULL))) p->ckind = PIC_CLINE; }
        else if (pc) { p->cw = (UWORD)((1 << planes) - 1); if (!(p->cerr = pchg(p, pc, pcl, NULL))) p->ckind = PIC_CPCHG; }
        else p->cerr = "STPC version 1 needs 1 plane, version 2 needs 2";
        if (p->ckind) p->cts = (LONG)p->h * p->cw * 2;
        else p->cw = p->sw = 0;
    }
    if (!mask) return NULL;
    if (p->ctab && (p->ckind == PIC_CSTPC || p->ckind == PIC_CLINE)) stpc(p, sc, scl, p->ctab);   /* checked in the header pass */
    if (p->ctab && p->ckind == PIC_CPCHG) pchg(p, pc, pcl, p->ctab);
    rowb = p->bpr;
    ps = (ULONG)rowb * p->h;
    if (p->pl && planes == 2) { p0 = p->pl; p1 = p->pl + ps; }
    q = body;
    for (y = 0; y < p->h; y++, mask += rowb) {
        for (pl = 0; pl < planes + mp; pl++)   /* masking 1: a mask plane follows, skipped */
            if (!(q = unpack(q, body + blen, pl < planes ? mask : NULL, pl == 0 ? p0 : pl == 1 ? p1 : NULL, rowb, comp)))
                return "ILBM BODY too short";
        padOff(mask, p->w, rowb);
        if (p0) { padOff(p0, p->w, rowb); padOff(p1, p->w, rowb); p0 += rowb; p1 += rowb; }
    }
    return NULL;
}

static const UBYTE dbl[16] = { 0x00, 0x03, 0x0c, 0x0f, 0x30, 0x33, 0x3c, 0x3f, 0xc0, 0xc3, 0xcc, 0xcf, 0xf0, 0xf3, 0xfc, 0xff };

static UBYTE fontRow(const UBYTE *row, UWORD off)
{
    UWORD v = (UWORD)(row[off >> 3] << 8);
    if (off & 7) v |= row[(off >> 3) + 1];
    return (UBYTE)(v >> (8 - (off & 7)));
}

void picTable(struct PicFont *pf, const UBYTE *data, UWORD mod, const UWORD *loc, UWORD lo, UWORD hi, WORD ys, WORD cw)
{
    UWORD c, n, pass, r;
    for (n = 0; n < 16; n++) pf->ch[n] = 0;
    pf->inv = 0; pf->ys = ys; pf->cw = cw;
    if (cw != 8 || ys < 1 || ys > 16) return;   /* the glyph method needs 8-pixel cells: spaces method only */
    for (pass = 0; pass < 2; pass++)            /* direct glyphs first: fewer inverse switches */
        for (c = lo; c <= hi; c++) {
            UWORD off = loc[2 * (c - lo)];
            UBYTE b;
            if (c < 32 || (c >= 127 && c < 160) || loc[2 * (c - lo) + 1] != 8) continue;   /* controls, CSI, narrow */
            b = fontRow(data, off);
            if (pass) b = (UBYTE)~b;
            for (n = 0; n < 16; n++)
                if (!pf->ch[n] && dbl[n] == b) {
                    pf->ch[n] = (UBYTE)c;
                    if (pass) pf->inv |= (UWORD)(1 << n);
                    for (r = 0; r < (UWORD)ys; r++) pf->rows[n][r] = fontRow(data + r * mod, off);
                }
        }
}

/* what each cell shows now on the row being drawn: its last band (glyph rows, or a uniform spaces band) */
#ifdef PIC_HOST
static WORD last[CELLS];
static UBYTE kind[CELLS], pat[CELLS];   /* kind: nibble of the glyph drawn, 16 = spaces band of pattern pat */
static UBYTE need[CELLS];
#else
/* last, kind, pat, need and op: one block AllocMem'd per picStream, sized to the picture's cells, and freed before it
   returns (not BSS: 13 KB taken by every SuperType run); picStream and its helpers are the only readers */
static WORD *last;
static UBYTE *kind, *pat, *need;
#endif
static void (*out)(UBYTE);

static void num(UWORD v)
{
    static const UWORD p10[] = { 10000, 1000, 100, 10, 1 };
    WORD k, any = 0;
    for (k = 0; k < 5; k++) {
        UBYTE x = '0';
        while (v >= p10[k]) { v -= p10[k]; x++; }
        if (x > '0' || any || k == 4) { out(x); any = 1; }
    }
}
static void csi(WORD v, UBYTE fin) { out(0x9b); if (v >= 0) num((UWORD)v); out(fin); }

static UBYTE shows(const struct PicFont *pf, WORD c, WORD y)
{
    WORD d = y - last[c];
    UBYTE g;
    if (d >= pf->ys) return 0;   /* no band reaches this row: the cleared window */
    if (kind[c] == 16) return pat[c];
    g = pf->rows[kind[c]][d];
    return (pf->inv >> kind[c]) & 1 ? (UBYTE)~g : g;
}

/* spaces method, cheap form (a 7 MHz 68000 console spends most time per escape, most of all per left offset change).
   A space prints one 4-pixel colour block at the left offset's phase (picture x & 3). Ops are the old run blocks:
   a run of 4+ set pixels is two blocks that end inside it, a shorter run spills right and a clear block at its end
   wipes the spill. Ops that overlap with different colours keep their left-to-right order; that is all the result
   depends on, so each op goes to the first phase pass after its last conflict: one offset change per pass, cursor
   skips (CSI n C) inside a pass, and SGR only when the colour changes */
#define MAXOPS (6 * CELLS + 4)
#ifdef PIC_HOST
static struct Op { WORD s, n, pass; UBYTE col; } op[MAXOPS];
#else
static struct Op { WORD s, n, pass; UBYTE col; } *op;
#endif
static WORD nops, maxn, curx, ccol, cinv;
static void addOp(WORD s, WORD n, UBYTE c)
{
    WORD i = nops++, j, lb = 0, e = (WORD)(s + (n << 2)), ph = (WORD)(s & 3);
    for (j = i - 1; j >= 0 && op[j].s + (maxn << 2) > s; j--)   /* starts never decrease, so older ops end before s */
        if (op[j].col != c && op[j].s < e && op[j].s + (op[j].n << 2) > s && op[j].pass >= lb) lb = (WORD)(op[j].pass + 1);
    op[i].s = s; op[i].n = n; op[i].col = c; op[i].pass = (WORD)(lb + ((ph - lb) & 3));
    if (n > maxn) maxn = n;
}

static void setx(WORD x) { if (curx != x) { csi(x, 'x'); curx = x; ccol = -1; } }
static void cr(void) { if (ccol) { out('\r'); ccol = 0; } }
static void sgr(WORD v) { if (cinv != v) { csi(v ? 7 : 0, 'm'); cinv = v; } }

static void spacesRow(const UBYTE *row, UWORD w, WORD x0)
{
    UWORD t = 0, a;
    WORD i, p, lastp = 0, c0, k;
    nops = 0; maxn = 0;
    for (;;) {
        for (; t < w && !(row[t >> 3] & (0x80 >> (t & 7))); t++) ;
        if (t >= w) break;
        a = t;
        for (; t < w && (row[t >> 3] & (0x80 >> (t & 7))); t++) ;
        if (t - a >= 4) {
            addOp((WORD)a, (WORD)((t - a) >> 2), 1);
            if ((t - a) & 3) addOp((WORD)(t - 4), 1, 1);
        } else { addOp((WORD)a, 1, 1); addOp((WORD)t, 1, 0); }
    }
    sgr(0); setx(x0); cr(); csi(-1, 'K');   /* the band clear runs from the window's left offset */
    for (i = 0; i < nops; i++) if (op[i].pass > lastp) lastp = op[i].pass;
    for (p = 0; p <= lastp && nops; p++)
        for (i = 0; i < nops; i++) {
            if (op[i].pass != p) continue;
            setx((WORD)(x0 + ((p & 3) << 1)));
            if (ccol < 0) cr();   /* once per offset change: later ops of the pass skip on from ccol */
            c0 = (WORD)(op[i].s >> 2);
            k = op[i].n;
            if (c0 < ccol) { k -= ccol - c0; c0 = ccol; }   /* same colour, same pass: already printed */
            if (k <= 0) continue;
            if (c0 - ccol == 1) { out(0x9b); out('C'); }
            else if (c0 > ccol) csi((WORD)(c0 - ccol), 'C');
            sgr(op[i].col);
            for (ccol = (WORD)(c0 + k); k > 0; k--) out(' ');
        }
}

WORD picStream(const struct Pic *p, const struct PicFont *pf, WORD x0, WORD y0, void (*put)(UBYTE))
{
    const UBYTE *row = p->mask;
    WORD cells = (WORD)((p->w + 3) >> 2), c, y, k, glyphs, lastNeed;
    UWORD t, r;
#ifndef PIC_HOST
    LONG bs = (6L * cells + 4) * sizeof(*op) + 5L * cells;   /* MAXOPS for this width, last (2), kind, pat, need */
    if (!(op = AllocMem(bs, MEMF_PUBLIC))) return 0;
    last = (WORD *)(op + 6 * cells + 4); kind = (UBYTE *)(last + cells); pat = kind + cells; need = pat + cells;
#endif
    out = put; cinv = 0;
    for (c = 0; c < cells; c++) last[c] = -32000;
    out(0x9b); out('0'); out(' '); out('p');   /* cursor off */
    csi(0, 'm'); out(12); csi(x0, 'x');          /* plain, clear the window, left offset */
    curx = x0; ccol = 0;
    for (y = 0; y < (WORD)p->h; y++, row += p->bpr) {
        lastNeed = -1; glyphs = 1;
        for (c = 0; c < cells; c++) {
            UBYTE nb = (UBYTE)(c & 1 ? row[c >> 1] & 15 : row[c >> 1] >> 4);
            need[c] = (UBYTE)(shows(pf, c, y) != dbl[nb]);
            if (need[c]) { lastNeed = c; if (!pf->ch[nb]) glyphs = 0; }
        }
        if (lastNeed < 0) continue;   /* nothing to draw: the next drawn row sets its own top offset */
        csi(y0 + y, 'y'); ccol = -1;
        if (glyphs) {
            setx(x0); cr();
            for (c = 0; c <= lastNeed; c++) {
                UBYTE nb = (UBYTE)(c & 1 ? row[c >> 1] & 15 : row[c >> 1] >> 4);
                for (k = c; k <= lastNeed && !need[k]; k++) ;
                if (k - c >= 3 || (k > c && !pf->ch[nb])) {   /* a skipped run; a cell with no glyph is never reprinted */
                    csi(k - c, 'C'); ccol += k - c; c = k - 1; continue;
                }
                sgr((WORD)((pf->inv >> nb) & 1));
                out(pf->ch[nb]); ccol++;
                last[c] = y; kind[c] = nb;
            }
            continue;
        }
        /* every band column is uniform afterwards */
        spacesRow(row, p->w, x0);
        for (c = 0; c < cells; c++) {
            last[c] = y; kind[c] = 16;
            pat[c] = dbl[c & 1 ? row[c >> 1] & 15 : row[c >> 1] >> 4];
        }
    }
    sgr(0);
    csi(y0 + (WORD)p->h, 'y'); ccol = -1; setx(x0); cr(); csi(-1, 'K');   /* the glyph rows hanging below the last row */
    for (r = 1, t = 0; t < p->h; t += (UWORD)pf->ys) r++;
    csi(-1, 'y'); csi(-1, 'x'); csi(0, 'm'); csi((WORD)r, 'H');
    out(0x9b); out(' '); out('p');               /* cursor on */
#ifndef PIC_HOST
    FreeMem(op, bs);
#endif
    return 1;
}

WORD picShapes(struct PicShapes *s, const UBYTE *data, UWORD mod, const UWORD *loc, UWORD lo, UWORD hi, WORD ys, WORD cw)
{
    UWORD c, r, k;
    UBYTE *g = s->rows;
    s->n = 0; s->ys = ys;
    if (cw != 8 || ys < 1 || ys > 16) return 0;
    s->pc[0] = 0;
    for (k = 1; k < 256; k++) s->pc[k] = (UBYTE)((k & 1) + s->pc[k >> 1]);   /* popcount: k >> 1 is done */
    for (c = lo; c <= hi && c < 256; c++) {
        UWORD off = loc[2 * (c - lo)];
        if (c < 32 || (c >= 127 && c < 160) || loc[2 * (c - lo) + 1] != 8) continue;   /* controls, CSI, narrow */
        s->ch[s->n++] = (UBYTE)c;
        for (r = 0; r < (UWORD)ys; r++) *g++ = fontRow(data + r * mod, off);
    }
    return (WORD)s->n;
}

/* index of the closest shape (k << 1 | inverse) to the cell's ys rows. Ties as tools/m3export3x.py encode():
   fewest wrong pixels, then space, then plain before inverse, then the lower char */
static UWORD closest(const struct PicShapes *s, const UBYTE *want)
{
    WORD k, r, ys = s->ys, max = (WORD)(ys << 3), bh = 32767, brk = 4, h, rk;
    UWORD bp = 0;
    const UBYTE *g = s->rows;
    for (k = 0; k < (WORD)s->n; k++, g += ys) {
        for (h = 0, r = 0; r < ys; r++) {
            h = (WORD)(h + s->pc[g[r] ^ want[r]]);
            if (h > bh && h + ((ys - 1 - r) << 3) < max - bh) break;   /* neither plain nor inverse can reach bh */
        }
        if (r < ys) continue;
        rk = (WORD)(s->ch[k] != 32 ? 2 : 0);
        if (h < bh || (h == bh && rk < brk)) { bh = h; brk = rk; bp = (UWORD)(k << 1); }
        h = (WORD)(max - h); rk++;
        if (h < bh || (h == bh && rk < brk)) { bh = h; brk = rk; bp = (UWORD)(k << 1 | 1); }
        if (!bh && brk < 3) break;   /* chars ascend, space came first: no later shape beats an exact plain one */
    }
    return bp;
}

void picGlyphs(const struct Pic *p, struct PicShapes *s, void (*put)(UBYTE))
{
    WORD cells = (WORD)((p->w + 3) >> 2), ys = s->ys, cx, r, n, inv = 0, same;
    UWORD y0;
    UBYTE want[16], prev[16];
    const UBYTE *rp = p->mask, *nrp = rp;
    out = put;
    out(0x9b); out('0'); out(' '); out('p');   /* cursor off */
    csi(0, 'm'); out(12);                      /* plain, clear the window and home */
    for (y0 = 0; y0 < p->h; y0 = (UWORD)(y0 + ys)) {
        for (cx = 0; cx < cells; cx++) {
            const UBYTE *q = rp + (cx >> 1);
            for (same = cx > 0, r = 0; r < ys; r++, q += p->bpr) {
                UBYTE nb = 0;
                if (y0 + r < p->h) nb = (UBYTE)(cx & 1 ? *q & 15 : *q >> 4);
                want[r] = dbl[nb];
                if (want[r] != prev[r]) same = 0;
                prev[r] = want[r];
            }
            if (!cx) nrp = q;   /* ys rows on: the next cell row */
            s->pick[cx] = same ? s->pick[cx - 1] : closest(s, want);
        }
        for (n = cells; n > 0 && !(s->pick[n - 1] & 1); n--) {   /* trailing blank cells: the clear shows them */
            const UBYTE *g = s->rows + (s->pick[n - 1] >> 1) * ys;
            for (r = 0; r < ys && !g[r]; r++) ;
            if (r < ys) break;
        }
        for (cx = 0; cx < n; cx++) {
            WORD v = (WORD)(s->pick[cx] & 1);
            if (v != inv) { out(0x9b); out('0'); if (v) { out(';'); out('7'); } out('m'); inv = v; }
            out(s->ch[s->pick[cx] >> 1]);
        }
        if (inv) { csi(0, 'm'); inv = 0; }   /* no style on the newline */
        out('\n');
        rp = nrp;
    }
    out(0x9b); out(' '); out('p');   /* cursor on; the prompt lands below the picture */
}

UBYTE picGroup(WORD pens, UBYTE ink, UBYTE paper)
{
    WORD g;
    for (g = (WORD)((pens > 16 ? 16 : pens) - 4); g >= 4; g -= 4)   /* below 16: HAM6 reads 16 and up as modify */
        if (ink >> 2 != g >> 2 && paper >> 2 != g >> 2) return (UBYTE)g;
    return 0;
}

WORD rbAlt(WORD ink, WORD depth, const UWORD *used, WORD n)
{
    WORD k;
    if (ink < 0 || ink > 3 || depth < 3) return 0;
    for (k = 0; k < n; k++) if (used[k] == (UWORD)(ink + 4)) return 0;
    return (WORD)(ink + 4);
}

#ifndef PIC_HOST
WORD picShapesFont(struct PicShapes *s, struct TextFont *tf)
{
    if (tf->tf_XSize != 8 || (tf->tf_Flags & FPF_PROPORTIONAL) || (tf->tf_Style & FSF_COLORFONT)) return 0;
    return picShapes(s, tf->tf_CharData, tf->tf_Modulo, (const UWORD *)tf->tf_CharLoc, tf->tf_LoChar, tf->tf_HiChar,
                     (WORD)tf->tf_YSize, 8);
}

void picFont(struct PicFont *pf, struct TextFont *tf)
{
    if (tf->tf_XSize != 8 || (tf->tf_Flags & FPF_PROPORTIONAL) || (tf->tf_Style & FSF_COLORFONT))
        picTable(pf, NULL, 0, NULL, 1, 0, (WORD)tf->tf_YSize, (WORD)tf->tf_XSize);   /* spaces method only */
    else picTable(pf, tf->tf_CharData, tf->tf_Modulo, (const UWORD *)tf->tf_CharLoc, tf->tf_LoChar, tf->tf_HiChar,
                  (WORD)tf->tf_YSize, 8);
}

WORD picBlit(struct ConUnit *cu, struct Pic *p, BPTR out, WORD *at, WORD *ax, WORD snap, WORD ink)
{
    struct Window *win = cu->cu_Window;
    struct RastPort *rp = win->RPort;
    p->pb = 0;   /* set by the 2-plane blit below (W250b) */
    WORD ry = cu->cu_YRSize, n = 0, t, h = (WORD)p->h, w = (WORD)p->w, room, clip = 0, y, x = cu->cu_XROrigin;
    UBYTE fg = rp->FgPen, bg = rp->BgPen, md = rp->DrawMode;
    /* the pens vtcon really draws with (rfProbe, as meltRun): its unit keeps cu_FgPen/cu_BgPen at 1/0 while it draws
       its default text (CCC) and paper (000) in two pens it picks per session (9 and 11 on the AGA rig, either way
       round; pen 0 is the Workbench backdrop colour, not its paper), so pen 1 on pen 0 put the picture in a box of
       the wrong paper. The paper is measured now, after the clear; the ink is the pen measured before the clear, or
       the cursor block's when vtcon shows one on the blank window (it has the text colour). A 1-plane STPC picture's
       mask is the solid picture box: one block in the ink pen is the right bitmap, the colour is the follower's.
       ink > -2: work() measured this window before the clear and the clear kept its paper (no BLACK): that measure
       (ink and rfPaper) stands, a blank window measures the same. A second scan of a 16-colour hires window cost the
       A500 about 0.7 s (W119): its bitplane DMA leaves the CPU few chip cycles */
    WORD dp = (WORD)(1 << rp->BitMap->Depth);
    if (ink < -1) ink = rfProbe(cu);
    p->ink = (UBYTE)(ink >= 0 && ink < dp ? ink : cu->cu_FgPen);
    p->paper = (UBYTE)(rfPaper >= 0 && rfPaper < dp ? rfPaper : cu->cu_BgPen);
    if ((ink < 0 || ink >= dp) && dp <= 16) {
        /* a blank window with no cursor has no text pen to measure: cu_FgPen 1 is near-black on vtcon's black paper
           (W118, rig 33), so the pen farthest in colour from the paper, cu_FgPen kept unless another is farther */
        struct ColorMap *cm = win->WScreen->ViewPort.ColorMap;
        LONG pc = GetRGB4(cm, p->paper), c;
        WORD k, s, e, d, best = -1;
        for (k = -1; k < dp; k++) {
            c = GetRGB4(cm, k < 0 ? cu->cu_FgPen : k);
            for (d = 0, s = 0; s <= 8; s += 4) { e = (WORD)(((c >> s) & 15) - ((pc >> s) & 15)); d += e < 0 ? -e : e; }
            if (d > best) { best = d; p->ink = (UBYTE)(k < 0 ? cu->cu_FgPen : k); }
        }
    }
    /* geometry check (lesson L7): a ROM unit behind another handler reports an empty cell */
    if (ry < 1 || cu->cu_XRSize < 1 || cu->cu_YMax < 1 || cu->cu_XRExtant <= cu->cu_XROrigin) return 0;
    if (snap) {   /* the copper grid is in beam position: the display window's left edge counts, not the column */
        WORD diw, res = pcpRes(&win->WScreen->ViewPort, &diw);
        /* first onto a whole lores pixel: PCP_BEAMX drops the odd hires column, which left the strips 1 px early */
        x += (WORD)(-(win->LeftEdge + x) & ((1 << res) - 1));
        x +=(WORD)(((4 - (PCP_BEAMX(diw, win->LeftEdge + x, res) & 3)) & 3) << res);
    }
    for (t = 0; t < h; t += ry) n++;
    if (n > cu->cu_YMax) { n = cu->cu_YMax; h = n * ry; clip = 1; }   /* one text row stays for the cursor */
    room = cu->cu_XRExtant - x + 1;
    if (room < 1) return 0;
    if (w > room) { w = room; clip = 1; }
    /* 3.x consoles scroll only the planes of the pens chosen so far (plane 0 on a fresh 2-plane Workbench shell), so
       any scroll would move plane 0 and leave plane 1 and the follower loses the picture: pen 3 once makes the
       console scroll both (sticky after the reset). The clip line goes before the blit: nothing scrolls it at once */
    if (p->pl && p->depth == 2) Write(out, "\x9b" "33m\x9b" "0m", 6);
    /* method S: pen 7 makes the console scroll planes 0-2, rp->Mask 0xff the rest (sticky, unverified on 3.x) */
    if (p->spl) { Write(out, "\x9b" "37m\x9b" "0m", 6); rp->Mask = 0xff; }
    if (clip) Write(out, "SuperType: picture clipped to the window\n", 41);
    else if (cu->cu_XCP) Write(out, "\n", 1);
    for (t = 0; t < n; t++) Write(out, "\n", 1);
    /* vtcon replies to the Write first and scrolls on its next frame, so the scroll landed between the blits (4 rows
       of the template's pen 0 above a picture shifted up); WAIT_CHAR makes it draw what was written now */
    WaitForChar(out, 0);
    y =cu->cu_YROrigin + (cu->cu_YCP - n) * ry;
    if (p->spl) {
        struct BitMap bm;   /* the dithered planes: pixel value = pen, a plain copy */
        UWORD d;
        InitBitMap(&bm, p->sdepth, (WORD)(p->bpr << 3), (WORD)p->h);
        for (d = 0; d < p->sdepth; d++) bm.Planes[d] = p->spl + d * p->spst;
        BltBitMapRastPort(&bm, 0, 0, rp, x, y, w, h, 0xc0);
    } else if (p->pl && p->depth == 2 && rp->BitMap && rp->BitMap->Depth >= 2) {
        struct BitMap bm;   /* the picture's planes as a 2-plane bitmap: pixel value = pen, stock pens */
        InitBitMap(&bm, 2, (WORD)(p->bpr << 3), (WORD)p->h);
        bm.Planes[0] = p->pl; bm.Planes[1] = p->pl + (LONG)p->bpr * p->h;
        /* pixel value 0 is the paper, as around the picture; the set pixels go to pen 0 on every plane and the blit
           ORs pens 1..3 in (it leaves planes 2 and up, so a set pixel is pen 1..3 on any depth) */
        UBYTE wm = rp->Mask;   /* vtcon leaves its write mask (the planes of its pens so far) on the shared RastPort:
                                  a plane outside it kept its old bits, so the pixels landed on pens the copper never
                                  recolours (stock colours only, W217). All planes: value 0 = paper, 1..3 = pens 1..3 */
        rp->Mask = 0xff;
        /* no mid-line copper slot: the follower sets the picture's pens at h 0 for the whole scanline, so pens 0..3
           would put the picture's colours in the window frame and the text (W250b); value v goes to pen pb + v */
        p->pb = p->ctab && p->ckind != PIC_CSTPC && fNoMid(&win->WScreen->ViewPort, rp->BitMap->Depth)
              ? picGroup((WORD)(1 << rp->BitMap->Depth), p->ink, p->paper) : 0;
        SetDrMd(rp, JAM1); SetAPen(rp, p->pb ? p->pb : p->paper); RectFill(rp, x, y, x + w - 1, y + h - 1);
        SetAPen(rp, p->pb); BltTemplate((PLANEPTR)p->mask, 0, p->bpr, rp, x, y, w, h);
        BltBitMapRastPort(&bm, 0, 0, rp, x, y, w, h, 0xe0);
        rp->Mask = wm;
        SetAPen(rp, fg); SetDrMd(rp, md);
    } else {
        SetAPen(rp, p->ink); SetBPen(rp, p->paper); SetDrMd(rp, JAM2);
        BltTemplate((PLANEPTR)p->mask, 0, p->bpr, rp, x, y, w, h);
        SetAPen(rp, fg); SetBPen(rp, bg); SetDrMd(rp, md);
    }
    *at = y; *ax = x; p->w = (UWORD)w; p->h = (UWORD)h;
    return 1;
}
#endif

/* ---- method S (W174): reduce, dither, pens ---- */
static UWORD sq[256];   /* n * n, built without a multiply table in ROM */
static const UBYTE black[3];

static const UBYTE *sCol(const struct Pic *p, UWORD i) { return i < p->ncm ? p->cm + i * 3 : black; }
static UBYTE q12(UWORD v) { v = (UWORD)((v + 8) >> 4); if (v > 15) v = 15; return (UBYTE)(v << 4 | v); }

static ULONG sDist(const UBYTE *a, WORD r, WORD g, WORD b)
{
    WORD d0 = a[0] - r, d1 = a[1] - g, d2 = a[2] - b;
    return (ULONG)sq[d0 < 0 ? -d0 : d0] + sq[d1 < 0 ? -d1 : d1] + sq[d2 < 0 ? -d2 : d2];
}

static UWORD sNear(const struct PicS *s, UWORD n, WORD r, WORD g, WORD b)
{
    UWORD t, best = 0;
    ULONG d, bd = 0xffffffff;
    for (t = 0; t < n; t++) if ((d = sDist(s->rgb[t], r, g, b)) < bd) { bd = d; best = t; }
    return best;
}

static ULONG udiv32(ULONG n, ULONG d)
{
    ULONG q = 0, r = 0;
    WORD i;
    for (i = 31; i >= 0; i--) { r = r << 1 | ((n >> i) & 1); if (r >= d) { r -= d; q |= (ULONG)1 << i; } }
    return q;
}

/* the next picture row (BODY from q on) as colour indices; NULL when the BODY ends early */
static const UBYTE *rowIdx(const struct Pic *p, const UBYTE *q, UBYTE *idx, UBYTE *tmp)
{
    UWORD pl, x;
    for (x = 0; x < p->w; x++) idx[x] = 0;
    for (pl = 0; pl < p->depth + p->mplane; pl++) {
        if (!(q = unpack(q, p->body + p->blen, NULL, tmp, p->bpr, p->comp))) return NULL;
        if (pl < p->depth)
            for (x = 0; x < p->w; x++) if (tmp[x >> 3] & (0x80 >> (x & 7))) idx[x] |= (UBYTE)(1 << pl);
    }
    return q;
}

static void sqInit(void) { UWORD x; ULONG v = 0; for (x = 0; x < 256; x++) { sq[x] = (UWORD)v; v += 2 * x + 1; } }

const char *picHist(const struct Pic *p, ULONG *cnt, UBYTE *idx, UBYTE *tmp)
{
    const UBYTE *q = p->body;
    UWORD x, y;
    sqInit();
    for (x = 0; x < 256; x++) cnt[x] = 0;
    for (y = 0; y < p->h; y++) {
        if (!(q = rowIdx(p, q, idx, tmp))) return "ILBM BODY too short";
        for (x = 0; x < p->w; x++) cnt[idx[x]]++;
    }
    return NULL;
}

void picFixed(struct PicS *s, const UBYTE *rgb, const UBYTE *mine, UWORD ncol)
{
    UWORD i, t;
    /* W231: s lives in picSPrep's AllocMem block (not cleared); nl = 0 here, or picDither indexes rgb[n - nl + i]
       with a stale nl and writes far outside s (zeroed the command's stack, PC 0, exec lists corrupt) */
    s->nl = 0;
    for (s->n = 0, i = 0; i < ncol && s->n < PICS_MAX; i++, rgb += 3)
        if (!mine[i]) { for (t = 0; t < 3; t++) s->rgb[s->n][t] = rgb[t]; s->pen[s->n++] = (UBYTE)i; }
}

UWORD picPalette(const struct Pic *p, const ULONG *cnt, struct PicS *s, UWORD k, UBYTE bits12, ULONG *wk)
{
    UWORD f = s->n, i, j, t, u = 0, it;
    UBYTE taken[256];
    const UBYTE *c;
    if (k > PICS_MAX - f) k = PICS_MAX - f;
    for (i = 0; i < 256; i++) { taken[i] = 0; if (cnt[i]) u++; }
    if (u < k) k = u;
    for (i = 0; i < 256; i++) {   /* wk[i]: distance from colour i to the nearest pen so far (fixed pens first) */
        c = sCol(p, i);
        wk[i] = sDist(s->rgb[sNear(s, s->n, c[0], c[1], c[2])], c[0], c[1], c[2]);
    }
    for (j = 0; j < k; j++) {   /* seeds: farthest used colour from every pen so far (covers the gamut), ties to the most used */
        WORD best = -1;
        for (i = 0; i < 256; i++)
            if (cnt[i] && !taken[i] && (best < 0 || wk[i] > wk[best] || (wk[i] == wk[best] && cnt[i] > cnt[best]))) best = (WORD)i;
        taken[best] = 1; c = sCol(p, (UWORD)best);
        for (t = 0; t < 3; t++) s->rgb[f + j][t] = c[t];
        for (i = 0; i < 256; i++) { ULONG d = sDist(c, sCol(p, i)[0], sCol(p, i)[1], sCol(p, i)[2]); if (d < wk[i]) wk[i] = d; }
    }
    s->n = f + k;
    for (it = 0; u > k && it < 6; it++) {   /* weighted Lloyd steps, the fixed pens stay put */
        for (j = 0; j < 4 * k; j++) wk[j] = 0;
        for (i = 0; i < 256; i++) {
            ULONG w = cnt[i] > 0xffff ? 0xffff : cnt[i];
            if (!w) continue;
            c = sCol(p, i);
            if ((t = sNear(s, s->n, c[0], c[1], c[2])) < f) continue;
            t = (UWORD)((t - f) << 2);
            wk[t] += w * c[0]; wk[t + 1] += w * c[1]; wk[t + 2] += w * c[2]; wk[t + 3] += w;
        }
        for (j = 0; j < k; j++)
            if (wk[4 * j + 3]) for (t = 0; t < 3; t++) s->rgb[f + j][t] = (UBYTE)udiv32(wk[4 * j + t] + (wk[4 * j + 3] >> 1), wk[4 * j + 3]);
    }
    if (bits12) for (j = f; j < s->n; j++) for (t = 0; t < 3; t++) s->rgb[j][t] = q12(s->rgb[j][t]);
    return k;
}

const char *picLines(const struct Pic *p, struct PicS *s, UWORD nl, UWORD *lt, ULONG *wk, UBYTE *idx, UBYTE *tmp)
{
    const UBYTE *q = p->body, *c;
    ULONG *fd = wk, *rc = wk + 256, *ac = wk + 512, d, bd, far;   /* ac: 4 per line colour */
    UBYTE *ul = (UBYTE *)(wk + 528), (*L)[3] = s->rgb + s->n;
    UWORD f = s->n, x, y, i, j, t, nu, it;
    WORD bt, fi;
    sqInit();
    for (i = 0; i < 256; i++) { c = sCol(p, i); fd[i] = sDist(s->rgb[sNear(s, f, c[0], c[1], c[2])], c[0], c[1], c[2]); rc[i] = 0; }
    for (y = 0; y < p->h; y++) {
        if (!(q = rowIdx(p, q, idx, tmp))) return "ILBM BODY too short";
        for (x = 0, nu = 0; x < p->w; x++) if (!rc[idx[x]]++) ul[nu++] = idx[x];
        if (!y) for (j = 0; j < nl; j++) {   /* seeds: the colour farthest from every target so far */
            for (i = 0, fi = 0, far = 0; i < nu; i++) {
                c = sCol(p, ul[i]); bd = fd[ul[i]];
                for (t = 0; t < j; t++) if ((d = sDist(L[t], c[0], c[1], c[2])) < bd) bd = d;
                if (bd >= far) { far = bd; fi = (WORD)ul[i]; }
            }
            for (c = sCol(p, (UWORD)fi), t = 0; t < 3; t++) L[j][t] = c[t];
        }
        for (it = 0; it < 4; it++) {   /* weighted Lloyd steps on this row's colours, the fixed targets stay put */
            for (j = 0; j < 4 * nl; j++) ac[j] = 0;
            for (i = 0, fi = -1, far = 0; i < nu; i++) {
                c = sCol(p, ul[i]); bd = fd[ul[i]]; bt = -1;
                for (j = 0; j < nl; j++) if ((d = sDist(L[j], c[0], c[1], c[2])) < bd) { bd = d; bt = (WORD)j; }
                if (bd > far) { far = bd; fi = (WORD)ul[i]; }
                if (bt < 0) continue;
                t = (UWORD)(bt << 2);
                ac[t] += rc[ul[i]] * c[0]; ac[t + 1] += rc[ul[i]] * c[1]; ac[t + 2] += rc[ul[i]] * c[2]; ac[t + 3] += rc[ul[i]];
            }
            for (j = 0; j < nl; j++)
                if (ac[4 * j + 3]) for (t = 0; t < 3; t++) L[j][t] = (UBYTE)udiv32(ac[4 * j + t] + (ac[4 * j + 3] >> 1), ac[4 * j + 3]);
                else if (fi >= 0) { for (c = sCol(p, (UWORD)fi), t = 0; t < 3; t++) L[j][t] = c[t]; fi = -1; }
        }
        for (j = 0; j < nl; j++, lt++) {   /* 12 bits: what the copper MOVE shows; the next row's seed */
            for (t = 0; t < 3; t++) L[j][t] = q12(L[j][t]);
            *lt = (UWORD)((L[j][0] >> 4) << 8 | (L[j][1] >> 4) << 4 | L[j][2] >> 4);
        }
        for (i = 0; i < nu; i++) rc[ul[i]] = 0;
    }
    s->n = f + nl; s->nl = nl; s->lt = lt - (LONG)p->h * nl;
    return NULL;
}

const char *picDither(const struct Pic *p, struct PicS *s, UBYTE *pl, UBYTE depth, LONG st, WORD *err, UBYTE *idx, UBYTE *tmp)
{
    const UBYTE *q = p->body, *c;
    const UWORD *lt = s->lt;
    WORD *e0 = err, *e1 = err + 3 * (p->w + 2), *sw, v[3], e;
    UWORD x, y, i, key, k;
    UBYTE ti, pen, d;
    for (i = 0; i < 3 * (p->w + 2); i++) e0[i] = 0;
    for (y = 0; y < p->h; y++, pl += p->bpr) {
        if (!(q = rowIdx(p, q, idx, tmp))) return "ILBM BODY too short";
        for (i = 0; i < 3 * (p->w + 2); i++) e1[i] = 0;
        for (i = 0; i < s->nl; i++, lt++)
            for (k = 0; k < 3; k++) s->rgb[s->n - s->nl + i][k] = (UBYTE)(((*lt >> (8 - 4 * k)) & 15) * 17);
        for (x = 0; x < p->w; x++) {
            WORD *a = e0 + 3 * (x + 1), *b = e1 + 3 * (x + 1);
            c = sCol(p, idx[x]);
            for (k = 0; k < 3; k++) { v[k] = (WORD)(c[k] + ((a[k] + 8) >> 4)); if (v[k] < 0) v[k] = 0; if (v[k] > 255) v[k] = 255; }
            key = (UWORD)((v[0] >> 3) << 10 | (v[1] >> 3) << 5 | v[2] >> 3);
            if ((ti = s->cache[key]) == 0xff)   /* shortcut: one lookup per 5-bit cell (centre colour), slight noise */
                ti = s->cache[key] = (UBYTE)sNear(s, s->n - s->nl, v[0] | 4, v[1] | 4, v[2] | 4);
            if (s->nl) {   /* the cache holds the fixed targets only; this row's line colours checked each pixel */
                ULONG d, bd = sDist(s->rgb[ti], v[0], v[1], v[2]);
                for (i = s->n - s->nl; i < s->n; i++) if ((d = sDist(s->rgb[i], v[0], v[1], v[2])) < bd) { bd = d; ti = (UBYTE)i; }
            }
            for (k = 0; k < 3; k++) {   /* Floyd-Steinberg, errors scaled by 16 */
                e = (WORD)(v[k] - s->rgb[ti][k]);
                a[3 + k] += (WORD)(7 * e); b[k - 3] += (WORD)(3 * e); b[k] += (WORD)(5 * e); b[3 + k] += e;
            }
            for (pen = s->pen[ti], d = 0; d < depth; d++, pen >>= 1)
                if (pen & 1) pl[d * st + (x >> 3)] |= (UBYTE)(0x80 >> (x & 7));
        }
        sw = e0; e0 = e1; e1 = sw;
    }
    return NULL;
}

UWORD picObtain(struct PicS *s, UWORD f, LONG (*get)(const UBYTE *rgb, void *ctx), void *ctx)
{
    UWORD i, j;
    LONG r;
    for (i = f, j = f; i < s->n; i++) {
        if ((r = get(s->rgb[i], ctx)) < 0) continue;
        s->rgb[j][0] = s->rgb[i][0]; s->rgb[j][1] = s->rgb[i][1]; s->rgb[j][2] = s->rgb[i][2]; s->pen[j++] = (UBYTE)r;
    }
    return s->n = j;
}

#ifndef PIC_HOST
extern struct IntuitionBase *IntuitionBase;
struct PicPens { struct Screen *scr; UWORD n; UBYTE v39; UBYTE pen[PICS_MAX]; UWORD old[PICS_MAX]; UWORD *lt; LONG lts; };   /* lt: PIC_CSLINE's table */

void picPensFree(struct PicPens *pp)
{
    struct Screen *s;
    ULONG lk;
    UWORD i;
    if (!pp) return;
    lk = LockIBase(0);
    for (s = IntuitionBase->FirstScreen; s && s != pp->scr; s = s->NextScreen) ;
    if (s) for (i = 0; i < pp->n; i++) {
        if (pp->v39) ReleasePen(s->ViewPort.ColorMap, pp->pen[i]);
        else SetRGB4(&s->ViewPort, pp->pen[i], (pp->old[i] >> 8) & 15, (pp->old[i] >> 4) & 15, pp->old[i] & 15);
    }
    UnlockIBase(lk);
    if (pp->lt) FreeMem(pp->lt, pp->lts);
    FreeMem(pp, sizeof(*pp));
}

/* the console's screen has 256 colours on planar chip bitmaps: method S from the file's STPS picture (W218) */
UBYTE picDeep(struct Window *win)
{
    return (UBYTE)(win->RPort->BitMap->Depth == 8 && GfxBase->LibNode.lib_Version >= 39
        && (GetBitMapAttr(win->WScreen->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD));
}

/* picObtain's pen source: a shared pen of colour c (3.x), or the next of pens 4..15 set to it (1.3) */
static LONG sGet(const UBYTE *c, void *ctx)
{
    struct PicPens *pp = ctx;
    struct ColorMap *cm = pp->scr->ViewPort.ColorMap;
    LONG r;
    if (pp->v39) r = ObtainPen(cm, (ULONG)-1, c[0] * 0x01010101, c[1] * 0x01010101, c[2] * 0x01010101, 0);
    else { r = 4 + pp->n; pp->old[pp->n] = (UWORD)GetRGB4(cm, r); SetRGB4(&pp->scr->ViewPort, r, c[0] >> 4, c[1] >> 4, c[2] >> 4); }
    if (r >= 0) pp->pen[pp->n++] = (UBYTE)r;
    return r;
}

WORD picSPrep(struct Pic *p, struct Window *win)
{
    struct Screen *scr = win->WScreen;
    struct ColorMap *cm = scr->ViewPort.ColorMap;
    UBYTE dp = win->RPort->BitMap->Depth, bits12 = 1;
    struct PicPens *pp;
    struct PicS *s;
    ULONG *cnt, *wk, c32[3];
    UBYTE *blk, *pl = NULL;
    LONG bs, ps = (LONG)p->bpr * p->h, n;
    UWORD i, j, k, f, top;
    UBYTE *mine, *rgb;
    const char *err;
    if (dp < 3 || dp > 8 || p->depth < 3 || p->ckind || !p->ncm) return 0;
    if (!(pp = AllocMem(sizeof(*pp), MEMF_PUBLIC | MEMF_CLEAR))) return 0;
    pp->scr = scr; pp->v39 = (UBYTE)(GfxBase->LibNode.lib_Version >= 39);
    /* the follower reads planes: no RTG (as follow()) */
    if (pp->v39 && !(GetBitMapAttr(scr->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD)) { FreeMem(pp, sizeof(*pp)); return 0; }
    if (pp->v39 && (GfxBase->ChipRevBits0 & GFXF_AA_LISA)) bits12 = 0;
    bs = 1024 + 16 * PICS_MAX + sizeof(struct PicS) + 32768 + 12 * ((LONG)p->w + 2) + p->w + p->bpr + 2;
    if (!(blk = AllocMem(bs, MEMF_PUBLIC))) { FreeMem(pp, sizeof(*pp)); return 0; }
    cnt = (ULONG *)blk; wk = cnt + 256; s = (struct PicS *)(wk + 4 * PICS_MAX);
    s->cache = (UBYTE *)(s + 1) + 12 * ((LONG)p->w + 2);
    for (n = 0; n < 32768; n++) s->cache[n] = 0xff;
    top = (UWORD)((1 << dp) - 1);
    mine = (UBYTE *)wk; rgb = mine + 256;   /* wk is free until picPalette */
    for (i = 0; i <= top; i++) mine[i] = 0;
    if (pp->v39) {   /* which pens are free now: taken and given straight back */
        LONG r;
        for (k = 0; k < PICS_MAX && (r = ObtainPen(cm, (ULONG)-1, 0, 0, 0, PEN_EXCLUSIVE | PEN_NO_SETCOLOR)) >= 0; k++) pp->pen[k] = (UBYTE)r;
        for (i = 0; i < k; i++) { ReleasePen(cm, pp->pen[i]); if (pp->pen[i] <= top) mine[pp->pen[i]] = 1; }
    } else for (i = 4; i <= (top > 15 ? 15 : top); i++) mine[i] = 1;   /* pens 4..15 */
    for (i = 0, k = 0; i <= top; i++) {   /* every other screen colour is a fixed, read-only target */
        k += mine[i];
        if (pp->v39) { GetRGB32(cm, i, 1, c32); for (j = 0; j < 3; j++) rgb[3 * i + j] = (UBYTE)(c32[j] >> 24); }
        else { n = GetRGB4(cm, i); for (j = 0; j < 3; j++) rgb[3 * i + j] = (UBYTE)(((n >> (8 - 4 * j)) & 15) * 17); }
    }
    if (pp->v39 && dp == 4 && k >= 1 && k <= 3) {   /* W187: 16 colours, 1..3 free: those pens change per line */
        LONG r;
        UWORD nl = 0;
        for (i = 0; i < k && (r = ObtainPen(cm, (ULONG)-1, 0, 0, 0, PEN_EXCLUSIVE | PEN_NO_SETCOLOR)) >= 0; i++) {
            for (j = nl++; j > 0 && pp->pen[j - 1] > (UBYTE)r; j--) pp->pen[j] = pp->pen[j - 1];   /* ascending: fFrag's order */
            pp->pen[j] = (UBYTE)r;
        }
        pp->n = nl;
        for (i = 0; i < nl; i++) mine[pp->pen[i]] = 2;
        for (i = 0; i <= top; i++) if (mine[i] == 1) mine[i] = 0;   /* free but not ours: a fixed target */
        pp->lts = 2 * (LONG)p->h * nl;
        if (nl && (pp->lt = AllocMem(pp->lts, MEMF_PUBLIC))) {
            picFixed(s, rgb, mine, (UWORD)(top + 1));
            f = s->n;
            if (!(err = picLines(p, s, nl, pp->lt, wk, (UBYTE *)s->cache + 32768, (UBYTE *)s->cache + 32768 + p->w))) {
                for (i = 0; i < nl; i++) { s->pen[f + i] = pp->pen[i]; p->ccyc |= (UWORD)(pp->pen[i] << (4 * i)); }
                if (!(pl = AllocMem(ps * dp + 4, MEMF_CHIP | MEMF_CLEAR))) err = "no chip memory";
                else err = picDither(p, s, pl, dp, ps, (WORD *)(s + 1), (UBYTE *)s->cache + 32768, (UBYTE *)s->cache + 32768 + p->w);
                if (!err) { p->ctab = pp->lt; p->ckind = PIC_CSLINE; p->cw = nl; p->sw = 0; p->crun = 0; }
                else p->ccyc = 0;
            }
            goto done;
        }
        for (i = 0; i < nl; i++) { ReleasePen(cm, pp->pen[i]); mine[pp->pen[i]] = 1; }   /* no memory: static S */
        pp->n = 0;
    }
    picFixed(s, rgb, mine, (UWORD)(top + 1));
    f = s->n;
    if (!(err = picHist(p, cnt, (UBYTE *)s->cache + 32768, (UBYTE *)s->cache + 32768 + p->w))) {
        k = picPalette(p, cnt, s, k, bits12, wk);
        picObtain(s, f, sGet, pp);   /* no pen obtained: the fixed screen colours alone */
        if (!(pl = AllocMem(ps * dp + 4, MEMF_CHIP | MEMF_CLEAR))) err = "no chip memory";
        else err = picDither(p, s, pl, dp, ps, (WORD *)(s + 1), (UBYTE *)s->cache + 32768, (UBYTE *)s->cache + 32768 + p->w);
    }
done:
    FreeMem(blk, bs);
    if (err) {
        if (pl) FreeMem(pl, ps * dp + 4);
        picPensFree(pp);
        return 0;
    }
    p->spl = pl; p->spst = ps; p->sdepth = dp; p->pens = pp;
    return 1;
}
#endif
