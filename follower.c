/* follower.c -- the resident picture follower and its copper colour (plan 11.7, M4, M6).
 *  - the command blits the picture and hands a job (window, place, pens, the mask in chip memory) to the public
 *    port "SuperType.picture"; with no port it starts the follower from its own seglist with CreateProc (V33)
 *    and clears cli_Module so the Shell keeps the code; the child frees its seglist with UnLoadSeg at the end;
 *  - one follower, one job: a second picture replaces the first (the old mask is freed, its pixels stay);
 *  - every 0.2 s (sooner after a scroll while the colour is shown: fProbe, W230): Ctrl-C (QUIT) ends it; the window is looked up under LockIBase (pointers and geometry only,
 *    no graphics, layers or DOS call while it is held); the screen bitmap is compared with the kept mask on
 *    about 16 rows: matching = nothing to do, background rows = damage (blitted again through a copy of the
 *    window's RastPort, so layers clip it), moved up by whole text lines = scrolled, other content with a layer
 *    in front = covered (kept), anything else = cleared or scrolled out (dropped after two looks);
 *  - window closed, cleared or QUIT: drop, RemPort, adopt a job that arrived meanwhile, else unload;
 *  - colour (PCHG on a 2-plane blit, STPC on the mask in fg): one piccopper fragment for the visible rows, PCHG pens
 *    per line at h 0, STPC pen fg per strip from the beam position of the picture's left edge. Quiet rule:
 *    a scroll moves it to the new line at once (no gap, W229); any other look than OK (damage, covered, gone),
 *    a window move or a dragged screen removes it at once;
 *    it comes back after 3 quiet looks (0.6 s). A fresh job shows on its first OK look and the command waits
 *    for that state (fHand), so the prompt returns with the colour on. Copper not ours (foreign UCopIns, no
 *    slot) or no memory: stock pens, job kept.
 * Parent and child share this seglist's statics: the child touches only fChild (read once) and locals; the
 * library bases are rewritten with the values they already hold.
 */
#ifdef FOL_HOST
typedef unsigned char UBYTE; typedef unsigned short UWORD; typedef short WORD;
typedef int LONG; typedef unsigned int ULONG;
#else
#include <exec/exec.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#endif
#ifdef FOL_HOST
#define PCP_HOST
#endif
#include "piccopper.h"
#include "follower.h"

/* 16 pixels of a big-endian plane row from pixel x on (bytes only: any alignment, any host) */
static UWORD bits16(const UBYTE *row, WORD x)
{
    const UBYTE *b = row + (x >> 3);
    ULONG v = ((ULONG)b[0] << 16) | ((ULONG)b[1] << 8) | b[2];
    return (UWORD)(v >> (8 - (x & 7)));
}

/* picture row r against the screen at window row y: bit 0 = equal, bit 1 = all background */
static WORD fRow(const struct PJob *j, const struct PView *v, WORD r, WORD y, WORD vw)
{
    const UBYTE *m = j->mask + (LONG)r * j->bpr;
    LONG off = (LONG)(v->wy + y + r) * v->bpr;
    WORD i, p, eq = 1, bg = 1, sx = v->wx + j->x;
    for (i = 0; i < vw; i += 16) {
        UWORD mw = (UWORD)((m[i >> 3] << 8) | m[(i >> 3) + 1]), any = 0;
        UWORD keep = vw - i >= 16 ? 0xffff : (UWORD)(0xffff << (16 - (vw - i)));
        for (p = 0; p < v->depth; p++) {
            UWORD s = bits16(v->pl[p] + off, sx + i), b = (j->bg >> p) & 1 ? 0xffff : 0;
            UWORD z = j->pb ? ((j->pb >> p) & 1 ? 0xffff : 0) : b;   /* value 0 in the picture's box (W250b) */
            UWORD e = j->spl ? (p < j->depth ? bits16(j->spl + p * j->spst + (LONG)r * j->bpr, i) : 0)
                             : (UWORD)(((j->fg >> p) & 1 ? mw : 0) | (b & ~mw));   /* method S: the kept planes */
            if (p < 2) any |= s;
            if ((s ^ (j->depth != 2 ? e : z)) & (j->depth != 2 ? keep : keep & ~mw)) eq = 0;
            if ((s ^ b) & keep) bg = 0;
        }
        /* 2-plane blit: pens 1..3 where the mask is set (planes 2 and up 0, pb's when set), the paper bg (pb) elsewhere */
        if (j->depth == 2 && (((any & mw) ^ mw) & keep)) eq = 0;
        if (!eq && !bg) return 0;
    }
    return eq | (bg << 1);
}

/* the kept rainbow's mask (W251): h rows of w pixels from sx, sy of the planes, bit set where the pixel is pen fg,
   compared word by word as fRow compares. Returns the rows from the top that hold only pens fg and bg: the first
   row with another pen (a cursor, coloured text) ends the job there, or the follower would read it as gone */
WORD fMask(UBYTE *const *pl, WORD depth, WORD bpr, WORD sx, WORD sy, WORD w, WORD h, UBYTE fg, UBYTE bg, UBYTE *mask, WORD mbpr)
{
    WORD r, i, p;
    for (r = 0; r < h; r++) {
        LONG off = (LONG)(sy + r) * bpr;
        UBYTE *m = mask + (LONG)r * mbpr;
        for (i = 0; i < w; i += 16) {
            UWORD keep = w - i >= 16 ? 0xffff : (UWORD)(0xffff << (16 - (w - i))), f = 0xffff, b = 0xffff;
            for (p = 0; p < depth; p++) {
                UWORD s = bits16(pl[p] + off, sx + i);
                f &= (fg >> p) & 1 ? s : (UWORD)~s;
                b &= (bg >> p) & 1 ? s : (UWORD)~s;
            }
            if ((UWORD)~(f | b) & keep) return r;
            f &= keep;
            m[i >> 3] = (UBYTE)(f >> 8); m[(i >> 3) + 1] = (UBYTE)f;
        }
    }
    return h;
}

WORD fVis(const struct PJob *j, const struct PView *v, WORD y, WORD *r0, WORD *r1, WORD *vw)
{
    WORD a = v->top - y, b = v->bot - y, w = v->right - j->x + 1;
    if (a < 0) a = 0;
    if (b > j->h - 1) b = j->h - 1;
    if (b > v->rows - 1 - v->wy - y) b = v->rows - 1 - v->wy - y;
    if (w > j->w) w = j->w;
    if (w > v->bpr * 8 - v->wx - j->x) w = v->bpr * 8 - v->wx - j->x;
    *r0 = a; *r1 = b; *vw = w;
    return a <= b && w > 0;
}

/* counts per kind over the sampled visible rows at window row y: n[0] other, n[1] equal, n[2] background only,
   n[3] equal and background (a blank picture row); 0 when nothing is visible */
static WORD scan(const struct PJob *j, const struct PView *v, WORD y, WORD phase, WORD *n)
{
    WORD r0, r1, vw, r, step = 1;
    n[0] = n[1] = n[2] = n[3] = 0;
    if (!fVis(j, v, y, &r0, &r1, &vw)) return 0;
    while (step * 16 < r1 - r0 + 1) step++;   /* about 16 rows, no divide */
    while (phase >= step) phase -= step;
    if (r0 + phase > r1) phase = 0;
    for (r = r0 + phase; r <= r1; r += step) n[fRow(j, v, r, y, vw)]++;
    return 1;
}

WORD fLook(const struct PJob *j, const struct PView *v, WORD phase, WORD *ny)
{
    WORD n[4], y, a;
    if (!scan(j, v, j->y, phase, n)) return F_GONE;   /* the whole picture is outside the window */
    if (!n[0] && !n[2]) return F_OK;
    if (!n[0] && !n[1]) return F_GONE;   /* only background: cleared */
    if (n[0] && v->front) return F_COVERED;
    /* equal and background rows are damage only if no scroll explains them: a 2-plane picture compares by "a pen
       set", so with a dense mask a one-line scroll reads as equal rows plus a paper bottom line, and the damage
       redraw in fg at the old place lost its pens and copper for good (W229, full Shell) */
    a = n[0] ? F_GONE : F_DAMAGED;
    for (y = j->y - j->ry; j->ry > 0 && scan(j, v, y, phase, n); y -= j->ry)   /* scrolled up by whole lines */
        if (!n[0] && !n[2] && n[1]) { *ny = y; return F_MOVED; }
    return a;
}

/* the per-frame scroll probe (W230): 16 screen words inside the visible picture (4 rows spread over it, 2 words
   across, planes 0..1), read again every frame while the colour is shown; a change wakes the full look early, so a
   scroll republishes within about 2 frames instead of up to 0.2 s. It only decides when to look, never what. */
#define FSN 16
struct FSnap { const UBYTE *row[FSN]; WORD x[FSN]; UWORD w[FSN]; WORD n; };

static WORD fSnap(const struct PJob *j, const struct PView *v, struct FSnap *s)
{
    WORD r0, r1, vw, k, c, p, r;
    s->n = 0;
    if (!fVis(j, v, j->y, &r0, &r1, &vw)) return 0;
    for (k = 0; k < 4; k++) {
        r = r0 + (WORD)(((LONG)(r1 - r0) * k) >> 2) + (k ? (r1 - r0 + 1) >> 3 : 0);   /* no divide: 0, 3/8, 5/8, 7/8 */
        for (c = 0; c < 2; c++)
            for (p = 0; p < v->depth && p < 2; p++) {
                s->row[s->n] = v->pl[p] + (LONG)(v->wy + j->y + r) * v->bpr;
                /* whole words inside the picture: text right of a narrow picture must not wake the look */
                s->x[s->n] = v->wx + j->x + (c && vw >= 32 ? ((vw >> 1) & ~15) : 0);
                s->w[s->n] = bits16(s->row[s->n], s->x[s->n]);
                s->n++;
            }
    }
    return s->n;
}

/* 1 when a sampled word changed since the last call (the values are taken again) */
static WORD fProbe(struct FSnap *s)
{
    WORD i, ch = 0;
    UWORD w;
    for (i = 0; i < s->n; i++)
        if ((w = bits16(s->row[i], s->x[i])) != s->w[i]) { s->w[i] = w; ch = 1; }
    return ch;
}

/* p: the next entry (a pointer: e[n] is a 32-bit multiply per field on the 68000), n: the count */
#define FENT(H, R, V) do { p->line = ln; p->h = (H); p->reg = (R); p->val = (V); p->lo = 0; p++; n++; } while (0)

/* the register of pixel value 0: picBlit draws it in the paper pen (vtcon: pen 8), not pen 0, the Workbench backdrop;
   pen 0 when the paper is one of pens 1..3, the picture's own (W213) */
#define FPZ(j) ((UWORD)(0x180 + 2 * ((j)->pb ? (j)->pb : (j)->bg > 3 ? (j)->bg : 0)))
#define FPR(j) ((UWORD)(0x180 + 2 * (j)->pb))   /* the register of the picture's value 0: pen 0 or pb (W250b) */

/* one run of MOVEs at h on line ln: bit 0 of m value 0 (colour v0) in register pz, bit k value k in register r0 + 2k
   (colours from c in order); rest: put back (0, PCP_REST). pz above pens 1..3 goes last: pcpValid wants ascending registers at one h
   (W213 fLine, W216 fFrag PCHG). Returns the count */
static LONG fPens(struct PcpEnt *p, WORD ln, UWORD h, UWORD pz, UWORD r0, WORD m, UWORD v0, const UWORD *c, WORD rest)
{
    LONG n = 0;
    WORD k;
    if ((m & 1) && pz == r0) FENT(h, pz, rest ? 0 : v0 & 0xfff);
    for (k = 1; k < 4; k++)
        if (m >> k & 1) FENT(h, (UWORD)(r0 + 2 * k), rest ? 0 : *c++ & 0xfff);
    if ((m & 1) && pz != r0) FENT(h, pz, rest ? 0 : v0 & 0xfff);
    if (rest) for (k = 1; k <= n; k++) p[-k].lo = PCP_REST;
    return n;
}

/* one row of PIC_CLINE on copper line ln: the run pens (crun) as one run of
   MOVEs ending one MOVE before hb (sorted by register, so pen 0 first; never left of the window's first WAIT he),
   then strip k's word at hb + k * sc for pen cyc[k % n], then pens 0..3 put back (PCP_REST) at the picture's right
   edge. Capped so the line's copper time fits one scanline: 1 WAIT + run + strips + put-back <= PCP_LINEMOVES, the
   put-back at 4 MOVEs a pen on AGA (LOCT pair, piccopper). Over it, the copper ran into the next line, whose WAIT then
   passed late: every line drifted about 7 colour clocks further, the colours slanted across the picture (W221, rig 33:
   57 MOVEs a line). OCS 640 pixels: 3 + 40 + 4 fits; AGA: 32 strips. A wider picture has no put-back and its pens at
   h 0 (W227, below). Pixel value 0 is drawn in the paper pen (picBlit), not pen 0: pen 0 is
   the Workbench backdrop on a console whose paper is another pen (vtcon: pen 8), so the run and put-back of value 0
   go to the paper's register (W213) */
/* rounded s / n for a sum of at most 40 nibbles: subtraction, no __divs from the linker (W250) */
static UWORD fMean(WORD s, WORD n)
{
    UWORD r = 0;
    for (s += n >> 1; s >= n; s -= n) r++;
    return r;
}

static LONG fLine(const struct PJob *j, const UWORD *c, WORD ln, WORD vw, struct PcpEnt *e)
{
    struct PcpEnt *p = e;
    LONG n = 0;
    WORD k, x, i, nr = 0, nc = (WORD)(j->ccyc & 15), max, skip;
    UWORD h, pz = FPZ(j);
    for (k = 0; k < 4; k++) nr += (WORD)(j->crun >> k & 1);
    /* 4 MOVEs spare: 1 WAIT + 55 MOVEs is 113 copper slots, the whole PAL line; one slot lost to bitplane DMA (AGA
       FMODE 3 hires) made every line start 2 colour clocks later, still slanted on rig 33 (W222) */
    max = PCP_LINEMOVES - 1 - nr - 4 * (j->aga ? 4 : 1) - 4;
    h = (UWORD)((WORD)j->hb - nr * PCP_MOVE < (WORD)j->he ? j->he : j->hb - nr * PCP_MOVE);
    /* beam line 255: graphics puts its WAIT (255, 0xde) for the lines past 255 after this line's MOVEs. A line that
       ends later reaches that WAIT on line 256, where it never passes: no line below got its colours (W225, rig 33:
       the picture's last 14 lines). So this one line ends by 0xde: fewer strips, the put-back stays */
    /* W227 (rig 33, 24-bit stock pens: the 16-MOVE put-back left 32 of 39 strips, the right 110 pixels stock): a
       picture with more strips than fit beside the put-back has none. Every pen the line sets goes to h 0 instead (a
       cycle-only pen: its first strip's colour), so the merge owes no base on the next picture line and gives the
       stock back at h 0 of the line after the last. Cost: the whole screen line shows the picture's pens. Pictures
       that fit keep the put-back. shortcut: a cycle with value 0 gets the merge's base for COLOR00 at h 0 each line */
    skip = j->nomid || ((WORD)j->cw - nr > max && (LONG)max * j->sw < vw);
    if (skip) {
        UWORD t[3], *q = t;
        const UWORD *r = c + (j->crun & 1);
        WORD m = (WORD)(j->crun & 15);
        max = PCP_LINEMOVES - 2 - 4 - 4;   /* 2 WAITs, 4 pens at h 0, the W222 spare */
        if (ln == j->wrap - 1 && (k = (WORD)(((WORD)(0xde - j->hb) >> 2) - 4)) < max) max = k;   /* W225, from hb */
        for (k = 1; k < 4; k++)
            if (m >> k & 1) *q++ = *r++;
            else if (j->nomid) {   /* no strips at all: the mean of the pen's strips across the line, not its first (W250) */
                WORD sr = 0, sg = 0, sb = 0, ns = 0;   /* at most 40 strips of 15: words */
                for (i = 0, x = 0; x < j->cw - nr; x++) {
                    if (i < 3 && ((j->ccyc >> (4 + 4 * i)) & 3) == k) { UWORD v = c[nr + x]; sr += v >> 8 & 15; sg += v >> 4 & 15; sb += v & 15; ns++; }
                    if (++i == nc) i = 0;
                }
                if (ns) { *q++ = (UWORD)(fMean(sr, ns) << 8 | fMean(sg, ns) << 4 | fMean(sb, ns)); m |= (WORD)(1 << k); }
            }
            else for (i = 0; i < nc && i < (WORD)j->cw - nr; i++)
                if (((j->ccyc >> (4 + 4 * i)) & 3) == k) { *q++ = c[nr + i]; m |= (WORD)(1 << k); break; }
        x = (WORD)fPens(p, ln, 0, pz, FPR(j), m, c[0], t, 0);
        h = (UWORD)(j->hb - nr * PCP_MOVE);   /* the strips from hb */
        if (j->nomid) max = 0;
    } else {
        if (ln == j->wrap - 1 && (k = (WORD)(((WORD)(0xde - h) >> 2) - (PCP_LINEMOVES - max))) < max) max = k;   /* >> 2: PCP_MOVE, no divide */
        x = (WORD)fPens(p, ln, h, pz, FPR(j), (WORD)(j->crun & 15), c[0], c + (j->crun & 1), 0);
    }
    p += x; n += x;
    c += nr;
    {   /* the PJob fields and the cycle's registers in locals: no reloads or variable shifts per entry (A500 W189) */
        WORD km = (WORD)j->cw - nr < max ? (WORD)j->cw - nr : max, sw = (WORD)j->sw;
        UWORD sc = j->sc, rg[16];   /* nc is 1..15 (ccyc & 15); past the 16 bits a pen is 0 */
        for (i = 0; i < 16; i++) rg[i] = (UWORD)(0x180 + (i < 3 ? 2 * ((j->ccyc >> (4 + 4 * i)) & 3) : 0));
        /* strips from the run's end: hb, unless the run was clamped to he (a picture within ~14 hires pixels of the
           window's left edge: hb rounds down, he up). Then later, never before the run: pcpValid wants ascending h
           (W219). shortcut: the strips land up to one MOVE (16 hires pixels) late there, as PCHG's fShow hb */
        for (k = 0, x = 0, i = 0, h += nr * PCP_MOVE; k < km && x < vw && h <= 0xe2; k++, x += sw, h += sc) {
            FENT(h, rg[i], c[k] & 0xfff);
            if (++i == nc) i = 0;   /* pen cyc[k % n], no division (68000 runtime) */
        }
    }
    if (!skip && h <= 0xe2) n += fPens(p, ln, h, pz, FPR(j), 15, 0, c, 1);
    return n;
}

LONG fFrag(const struct PJob *j, WORD line, WORD r0, WORD r1, WORD vw, struct PcpEnt *e)
{
    LONG n = 0;
    WORD r, k, x, ln, cw = j->cw > 3 ? 3 : (WORD)j->cw;   /* a 2-plane picture has pens 1..3 */
    WORD m = (WORD)(((1 << cw) - 1) << 1 | (j->back != 0));   /* PCHG: pens 1..cw, value 0 when BACKGROUND */
    UWORD h, ink = (UWORD)(0x180 + 2 * j->fg);
    for (r = r0; r <= r1; r++) {
        const UWORD *c = j->ctab + (LONG)r * j->cw;
        struct PcpEnt *p = e + n;   /* one multiply per row */
        ln = line + r;
        if (j->ckind == 2) {   /* PIC_CSTPC: strips back to back (piccopper gives them one WAIT when sc is PCP_MOVE) */
            /* the mask's 0 pixels are the paper pen (picBlit JAM2; vtcon: pen 8), so the paper's register, not
               COLOR00 (W215, as fLine W213); alone at h 0, the strips start at hb > 0, so registers stay ascending */
            if (j->back) FENT(0, (UWORD)(0x180 + 2 * j->bg), j->base[0] & 0xfff);
            WORD kc = (WORD)j->cw, sw = (WORD)j->sw;   /* locals: no PJob reloads per entry (A500 W189) */
            /* beam line 255 ends by graphics' wrap WAIT (255, 0xde), as fLine (W225): room for a 4-MOVE AGA put-back */
            UWORD sc = j->sc, hm = (UWORD)(ln == j->wrap - 1 ? 0xde - 4 * PCP_MOVE : 0xe2);
            for (k = 0, x = 0, h = j->hb; k < kc && x < vw && h <= hm; k++, x += sw, h += sc)
                FENT(h, ink, c[k] & 0xfff);
            if (h <= hm) { FENT(h, ink, 0); p[-1].lo = PCP_REST; }   /* else the merge's base at h 0 of the next line */
            continue;
        }
        if (j->ckind == 4) {   /* PIC_CSLINE (W187): the obtained pens at h 0, in h-blank (OCS 4 planes has no mid-line
                                  slot); no put-back: the pens are ours alone, the merge gives stock after the last row.
                                  LACE: as PCHG below, even rows only, an odd first row on its pair's line */
            if (j->lace && (ln & 1)) { if (r != r0) continue; ln--; }
            for (k = 0; k < cw; k++) FENT(0, (UWORD)(0x180 + 2 * ((j->ccyc >> (4 * k)) & 15)), c[k] & 0xfff);
            continue;
        }
        if (j->ckind == 3) {   /* PIC_CLINE (method C): fLine */
            n += fLine(j, c, ln, vw, e + n);
            continue;
        }
        /* PIC_CPCHG: the pens only between the window's columns (plan 0.2 Window tier): one run of MOVEs from hb
           (its last lands on the picture's first column), put back (PCP_REST) from he, the picture's right edge.
           LACE: rows y and y + 1 share a field line and a second wait at a passed column runs late (piccopper.h),
           so h > 0 entries go on even rows only; an odd first row takes its pair's line */
        if (j->lace && (ln & 1)) { if (r != r0) continue; ln--; }
        /* BACKGROUND in the paper's register, not COLOR00 (W216, as fLine W213 and STPC W215) */
        x = (WORD)fPens(p, ln, j->hb, FPZ(j), FPR(j), m, j->base[0], c, 0);
        p += x; n += x;
        if (j->he > 0xe2) continue;   /* past the last WAIT column: the merge's base at h 0 of the next line */
        n += fPens(p, ln, j->he, FPZ(j), FPR(j), m, 0, c, 1);
    }
    return n;
}
#undef FENT

#ifndef FOL_HOST
#define FPORT "SuperType.picture"
#define FVER 15   /* 2: state byte (colour); 3: pdone; 4: PJob he, lace; 5: PJob spl, spst, pens; 6: PJob crun, ccyc; 7: PIC_CSLINE; 8: PJob wrap, strip cost (W221, W222, W225); 9: no put-back on wide method C lines, STPC wrap (W227); 10: a scroll moves the fragment at once, scroll before damage (W229); 11: per-frame scroll probe (W230); 12: a dead registry's list is taken over (W233); 13: the look on the first changed frame (W234); 14: PJob nomid, h 0 pens without mid-line copper (W250); 15: PJob pb, the picture off the frame pens (W250b) */
#define FSTACK 16384   /* piccopper needs 16384 */

struct PPort { struct MsgPort mp; UWORD ver; struct PJob *next; BPTR seg; UBYTE state, pdone; };
struct PPort *fChild;

static void fFree(struct PJob *j)
{
    if (!j) return;
    FreeMem(j->mask, j->ms);
    if (j->spl) FreeMem(j->spl, j->spst * j->depth + 4);
    picPensFree(j->pens);
    FreeMem(j, sizeof(*j));
}

const char *fHand(struct PJob *j)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = (struct CommandLineInterface *)BADDR(me->pr_CLI);
    struct PPort *p = NULL;
    struct MsgPort *child;
    WORD i, taken;
    UBYTE st = FS_WAIT;
    for (i = 0; i < 10; i++) {   /* an older follower (other version word): Ctrl-C, up to 1 second to go */
        Forbid();
        if (!(p = (struct PPort *)FindPort(FPORT))) break;   /* still in Forbid */
        if (p->ver == FVER) { if (p->next) fFree(p->next); p->next = j; p->state = FS_WAIT; Permit(); goto wait; }
        if (!i && p->mp.mp_SigTask) Signal(p->mp.mp_SigTask, SIGBREAKF_CTRL_C);
        Permit();
        Delay(5);
    }
    if (p) { fFree(j); return "an older follower does not stop"; }
    /* resident command: no seglist of our own to keep */
    if (!cli || !cli->cli_Module || !(p = AllocMem(sizeof(*p), MEMF_PUBLIC | MEMF_CLEAR))) {
        Permit(); fFree(j); return "no follower: the picture is not tracked";
    }
    p->mp.mp_Node.ln_Name = FPORT;
    p->mp.mp_Node.ln_Type = NT_MSGPORT;
    p->mp.mp_Flags = PA_IGNORE;
    p->mp.mp_MsgList.lh_Head = (struct Node *)&p->mp.mp_MsgList.lh_Tail;
    p->mp.mp_MsgList.lh_TailPred = (struct Node *)&p->mp.mp_MsgList.lh_Head;
    p->ver = FVER; p->next = j; p->seg = cli->cli_Module;
    AddPort(&p->mp);
    Permit();
    fChild = p;   /* the child reads it in entry(); the parent never runs entry() again */
    if (!(child = CreateProc(PCP_PICTURE, 0, p->seg, FSTACK))) {
        Forbid(); RemPort(&p->mp); fFree(p->next); Permit();   /* next: ours or a newer command's job */
        FreeMem(p, sizeof(*p)); fChild = 0;
        return "no follower process";
    }
    cli->cli_Module = 0;   /* the follower owns the code now */
    Forbid(); p->mp.mp_SigTask = (struct Task *)((UBYTE *)child - sizeof(struct Task)); Permit();
wait:
    /* until the follower took it and set the colour state (A500: 2.4 s idle, 4.6 s seen under load), 10 seconds
       at most: the prompt comes back with the colour on. FS_LATER ends the wait when there is nothing to show yet */
    for (i = 0; i < 250; i++) {
        Forbid();
        p = (struct PPort *)FindPort(FPORT);
        taken = !p || p->next != j;
        st = p ? p->state : FS_WAIT;
        Permit();
        if (taken && st != FS_WAIT) break;
        Delay(2);
    }
    if (st == FS_COPPER) return "copper colour is used by another program, stock pens";
    if (st == FS_NOMEM) return "no memory for the colour list, stock pens";
    if (st == FS_STRIP) return "strip colour needs a screen that is not interlaced and has mid-line copper time (not hires 8+ colours before AGA), strips of 16 hires (8 lores) pixels or wider and an ink pen 1 to 31, stock pens";
    return NULL;
}

/* the starting command's last act: from here on the follower may unload the seglist when it goes.
   shortcut: Permit and the return after it still run from the seglist; an exit in Forbid via the ROM if ever seen */
void fDone(void)
{
    if (!fChild) return;
    Forbid(); fChild->pdone = 1; Permit();
}

WORD fQuit(void)
{
    struct PPort *p;
    Forbid();
    if ((p = (struct PPort *)FindPort(FPORT)) && p->mp.mp_SigTask) Signal(p->mp.mp_SigTask, SIGBREAKF_CTRL_C);
    Permit();
    return p != NULL;
}

/* after fQuit, outside Forbid: up to 5 seconds for the follower to go (it frees all it holds before its port
   goes), so "stopping" means stopped and a QUIT right after prints "not running" (A500: pcpClose takes a while) */
void fGone(void)
{
    WORD i, up = 1;
    for (i = 0; i < 50 && up; i++) {
        Forbid(); up = FindPort(FPORT) != NULL; Permit();
        if (up) Delay(5);
    }
}

/* one look: the window under LockIBase, then compare and redraw outside it */
/* peek: no damage redraw (the look right after a probe change may land inside the console's scroll) */
static WORD fStep(struct PJob *j, struct PView *vv, WORD phase, WORD peek)
{
    struct PView v;
    struct RastPort rp;
    struct Screen *s;
    struct Window *w = NULL;
    struct Layer *l;
    struct BitMap *bm;
    ULONG lk;
    WORD a, ny, r0, r1, vw, i;
    lk = LockIBase(0);
    for (s = IntuitionBase->FirstScreen; s && !w; s = s->NextScreen)
        for (w = s->FirstWindow; w && w != j->win; w = w->NextWindow) ;
    if (w) {
        bm = w->WScreen->RastPort.BitMap;
        v.depth = bm->Depth > 8 ? 8 : bm->Depth;
        for (i = 0; i < v.depth; i++) v.pl[i] = bm->Planes[i];
        v.bpr = (WORD)bm->BytesPerRow; v.rows = (WORD)bm->Rows;
        v.wx = w->LeftEdge; v.wy = w->TopEdge;
        v.top = w->BorderTop; v.bot = w->Height - w->BorderBottom - 1; v.right = w->Width - w->BorderRight - 1;
        v.front = 0; v.scr = w->WScreen; v.sy = w->WScreen->TopEdge;
        for (l = w->WLayer ? w->WLayer->front : NULL; l; l = l->front)
            if (l->bounds.MaxX >= v.wx + j->x && l->bounds.MinX < v.wx + j->x + j->w
                && l->bounds.MaxY >= v.wy + j->y && l->bounds.MinY < v.wy + j->y + j->h) v.front = 1;
        rp = *w->RPort;
    }
    UnlockIBase(lk);
    if (!w) return F_CLOSED;
    a = fLook(j, &v, phase, &ny);
    if (a == F_MOVED) j->y = ny;   /* damage at the new place is seen on the next look */
    if (a == F_DAMAGED && !peek && fVis(j, &v, j->y, &r0, &r1, &vw)) {
        SetAPen(&rp, j->fg); SetBPen(&rp, j->bg); SetDrMd(&rp, JAM2);
        /* shortcut: a 2-plane picture comes back in fg only (its planes are freed after the blit); keep the planes
           in the job if damage redraws turn out common */
        if (j->spl) {   /* method S: the kept planes back */
            struct BitMap bm;
            WORD d;
            InitBitMap(&bm, j->depth, (WORD)(j->bpr << 3), j->h);
            for (d = 0; d < j->depth; d++) bm.Planes[d] = j->spl + d * j->spst;
            BltBitMapRastPort(&bm, 0, r0, &rp, j->x, j->y + r0, vw, r1 - r0 + 1, 0xc0);
        } else
        BltTemplate((PLANEPTR)(j->mask + (LONG)r0 * j->bpr), 0, j->bpr, &rp, j->x, j->y + r0, vw, r1 - r0 + 1);
    }
    *vv = v;
    return a;
}

/* the fragment off: pcpClose while the screen is open, else pcpDrop (CloseScreen freed the list).
   shortcut: the screen can close between the look and pcpClose; one LockIBase across both if that is ever seen */
static void fOff(WORD *slot, void *scr)
{
    struct Screen *s;
    ULONG lk;
    if (*slot < 0) return;
    lk = LockIBase(0);
    for (s = IntuitionBase->FirstScreen; s && s != scr; s = s->NextScreen) ;
    UnlockIBase(lk);
    if (s) pcpClose(*slot); else pcpDrop(*slot);
    *slot = -1;
}

/* the colour on: FS_SHOWN, FS_WAIT (nothing visible yet) or a refusal */
/* OCS/ECS: hires 4 planes fetch on every DMA slot of the display, so a MOVE at h > 0 waits for the right border
   and the next line's WAIT passes late (W250, A500 16-colour Shell: picture colours in the right border, lines
   out of step). shortcut: hires 3 planes and lores 5-6 planes counted as none too (plan: unmeasured).
   picBlit asks too: on such a screen it draws in pens picGroup picks (W250b) */
UBYTE fNoMid(struct ViewPort *vp, WORD depth)
{
    WORD diw, res = pcpRes(vp, &diw);
    return (UBYTE)(!(GfxBase->LibNode.lib_Version >= 39 && (GfxBase->ChipRevBits0 & GFXF_AA_ALICE)) && depth > (res ? 2 : 4));
}

static UBYTE fShow(struct PJob *j, const struct PView *v, WORD *slot, struct PcpEnt **fe, LONG *fc)
{
    struct ViewPort *vp = &((struct Screen *)v->scr)->ViewPort;
    WORD r0, r1, vw, diw, res;
    if (!fVis(j, v, j->y, &r0, &r1, &vw)) return FS_WAIT;
    res = pcpRes(vp, &diw);   /* the beam positions, from the same source as picBlit's snap */
    j->wrap = (WORD)(256 - GfxBase->ActiView->DyOffset - vp->DyOffset);   /* the screen line after beam line 255 */
    j->aga = (UBYTE)(GfxBase->LibNode.lib_Version >= 39 && (GfxBase->ChipRevBits0 & GFXF_AA_ALICE));   /* as pcpSet */
    j->nomid = fNoMid(vp, v->depth);
    if (j->ckind == 2) {   /* PIC_CSTPC: the strips */
        if (j->nomid) return FS_STRIP;
        j->sc = j->sw >> (res + 1);   /* screen pixels per colour clock: 2 << res */
        if ((vp->Modes & LACE) || j->sc < PCP_MOVE || (UWORD)(j->sc << (res + 1)) != j->sw || !j->fg || j->fg > 31)
            return FS_STRIP;   /* LACE: an h > 0 run on odd rows is unproven (piccopper.h), plan 11.6 refuses D */
        j->hb = PCP_WAITH(diw, v->wx + j->x, res);
    } else if (j->ckind == 3) {   /* PIC_CLINE: strips as STPC, the run left of them never left of the window (he) */
        j->sc = j->sw >> (res + 1);
        if ((vp->Modes & LACE) || j->sc < PCP_MOVE || (UWORD)(j->sc << (res + 1)) != j->sw) return FS_STRIP;
        j->hb = PCP_WAITH(diw, v->wx + j->x, res);
        j->he = (UWORD)(((PCP_BEAMX(diw, v->wx, res) - PCP_LEAD + 3) >> 2) << 1);   /* first WAIT whose MOVE lands in the window */
        /* a window at the screen's left edge has only the border left of it, and the border shows COLOR00 alone: a run
           without COLOR00 may start in the blank, so the strips start at hb, not 3 MOVEs (48 hires pixels) late (W225) */
        if (!v->wx && j->bg > 3) j->he = 0;
    } else {   /* PIC_CPCHG: the pen run and its put-back at the window's columns (fFrag) */
        WORD lw, hb = (WORD)PCP_WAITH(diw, v->wx + j->x, res) - ((j->cw > 3 ? 3 : (WORD)j->cw) + (j->back != 0) - 1) * PCP_MOVE;
        lw = (WORD)(((PCP_BEAMX(diw, v->wx, res) - PCP_LEAD + 3) >> 2) << 1);   /* first WAIT whose MOVE lands in the window */
        j->hb = (UWORD)(hb < lw ? lw : hb);   /* shortcut: a picture closer than 3 MOVEs to the window's left edge gets its last pens up to 32 hires pixels late */
        j->he = (UWORD)(((PCP_BEAMX(diw, v->wx + j->x + vw, res) - PCP_LEAD + 3) >> 2) << 1);   /* first WAIT at or past the right edge */
        if (j->he <= j->hb) j->he = j->hb + 2;
        j->lace = (vp->Modes & LACE) != 0;
        if (j->nomid) { j->hb = 0; j->he = 0xffff; }   /* the pens at h 0 on the whole line, the merge's base after the last */
    }
    if (*slot < 0) { if ((*slot = pcpOpen(vp)) < 0) return FS_COPPER; pcpClass(*slot, PCP_CLS_PICTURE); }   /* wins over console rows and bands */
    if (!*fe) {
        *fc = (LONG)j->h * (j->cw + 6);   /* PCHG: up to 4 pens and 4 put-backs per row */
        if (!(*fe = AllocMem(*fc * sizeof(**fe), MEMF_PUBLIC))) return FS_NOMEM;
    }
    switch (pcpSet(*slot, *fe, fFrag(j, v->wy + j->y, r0, r1, vw, *fe))) {
    case PCP_NOMEM: return FS_NOMEM;   /* the slot copy, merge table or list: about 430 KB public for 640x256 strips */
    case PCP_FAIL: return FS_COPPER;
    case PCP_YIELD: return FS_WAIT;   /* another program's list (Happy Cursor RAINBOW): retried every look */
    }
    return FS_SHOWN;
}

LONG fRun(struct PPort *p)
{
    struct PJob *j = NULL;
    struct Library *d, *g, *in;
    struct PView v;
    struct PcpEnt *fe = NULL;
    void *scr = NULL;
    BPTR seg = p->seg;
    LONG fc = 0;
    WORD gone = 0, phase = 0, a, slot = -1, quiet = 0, line = 0, col = 0;
    UBYTE st, shown = 0;
    struct FSnap sn;
    WORD k, early = 0;
    d = OpenLibrary("dos.library", 33);
    g = OpenLibrary("graphics.library", 33);
    in = OpenLibrary("intuition.library", 33);
    DOSBase = (struct DosLibrary *)d; GfxBase = (struct GfxBase *)g; IntuitionBase = (struct IntuitionBase *)in;
    for (;;) {
        Forbid();
        if (p->next) {   /* a second picture replaces the first */
            Permit();
            fOff(&slot, scr); shown = 0; early = 0;
            if (fe) { FreeMem(fe, fc * sizeof(*fe)); fe = NULL; }
            Forbid();
            fFree(j); j = p->next; p->next = NULL; gone = 0; quiet = 2;   /* fresh: shown on the first OK look */
            p->state = j->ctab && (j->ckind == 2 || j->ckind == 4 || ((j->ckind == 1 || j->ckind == 3) && j->depth == 2)) ? FS_WAIT : FS_STOCK;   /* PIC_CSTPC, PIC_CSLINE; PIC_CPCHG, PIC_CLINE */
            if (p->state == FS_STOCK) j->ctab = NULL;
        }
        if (!j || !d || !g || !in) {   /* nothing to follow: go, unless a job arrived */
            if (p->next) { Permit(); continue; }
            /* the command that started us may still run code from seg (fHand's wait, its exit): keep it loaded */
            if (!p->pdone) { Permit(); Delay(5); continue; }
            RemPort(&p->mp);   /* stays in Forbid to the end: port gone = all freed, for fGone */
            break;
        }
        Permit();
        if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) { fOff(&slot, scr); fFree(j); j = NULL; continue; }   /* QUIT */
        a = fStep(j, &v, phase, early);
        if (early && a != F_MOVED && a != F_OK) {   /* not a finished scroll: the still frame first, as W230 */
            for (k = 0; k < 10; k++) { WaitTOF(); if (!fProbe(&sn)) break; }
            a = fStep(j, &v, phase, 0);
        }
        early = 0;
        if (++phase >= 16) phase = 0;
        if (a == F_CLOSED || (a == F_GONE && ++gone >= 2)) { fOff(&slot, scr); shown = 0; fFree(j); j = NULL; continue; }
        if (j->ctab) {   /* quiet rule (plan 11.7): any change off at once, back after 3 quiet looks */
            if (a == F_MOVED && shown && !v.sy && v.scr == scr && v.wx == col && !pcpLost()) {
                /* a scroll only moves the picture: republish at the new line at once, pcpSet swaps the list
                   whole, so no stock gap (W229); a failed republish falls to off, retried by the quiet rule */
                line = v.wy + j->y;
                if (fShow(j, &v, &slot, &fe, &fc) != FS_SHOWN) { pcpSet(slot, NULL, 0); shown = 0; quiet = 0; }
            } else if (a != F_OK || v.sy || (slot >= 0 && v.scr != scr) || (shown && v.wy + j->y != line)
                || (shown && v.wx != col)   /* the colour follows the window's beam column */
                || (shown && pcpLost())) {   /* another program took the list or removed it: off, then retried */
                if (shown) { pcpSet(slot, NULL, 0); shown = 0; }
                if (v.scr != scr) fOff(&slot, scr);
                quiet = 0;
            } else if (!shown && ++quiet >= 3) {
                scr = v.scr; line = v.wy + j->y; col = v.wx;
                if ((st = fShow(j, &v, &slot, &fe, &fc)) == FS_SHOWN) shown = 1;
                else if (st != FS_WAIT) { j->ctab = NULL; fOff(&slot, scr); }   /* refused: stock pens, job kept */
                if (st != FS_WAIT) p->state = st;
            }
        }
        if (p->state == FS_WAIT) p->state = FS_LATER;   /* looked, nothing shown yet: the command stops waiting */
        if (a != F_GONE) gone = 0;
        if (shown && fSnap(j, &v, &sn)) {   /* up to 10 frames; the first changed frame looks at once, so a scroll
                                               republishes one frame sooner than W230's still-frame wait (W234) */
            for (k = 0; k < 10 && !early; k++) { WaitTOF(); early = fProbe(&sn); }
        } else Delay(10);
    }
    /* still in Forbid from the RemPort: slot is -1 here (every path that drops j turns the fragment off first), so
       no LockIBase; FreeMem and closing ROM libraries do not break Forbid. The code goes with the seglist: nothing
       may run after Permit, and the task ends on return */
    if (fe) FreeMem(fe, fc * sizeof(*fe));
    fFree(j);
    FreeMem(p, sizeof(*p));
    if (in) CloseLibrary(in);
    if (g) CloseLibrary(g);
    UnLoadSeg(seg);
    if (d) CloseLibrary(d);
    return 0;
}
#endif
