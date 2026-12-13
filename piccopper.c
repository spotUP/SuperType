/* piccopper.c -- fragments to one user copper list, shared through the "UCopShare" registry (plan 11.3, 11.8).
 *  - a client takes one of 4 slots (pcpOpen) and states its colour as entries (line, h, register, value, AGA low
 *    nibbles) (pcpSet);
 *  - every change merges all fragments: per line, h and register the fragment of the highest priority class wins
 *    (version 6: picture > console row > band), then the one with the fewest lines (a cursor beats a rainbow); an
 *    entry at h > 0 is dropped when a higher fragment holds that register there (set it at h 0 of the line, or at
 *    an earlier h > 0 not yet put back); a line over PCP_LINEMOVES keeps only its highest class; a register goes back to the base on the line after the last entry that set it, so a
 *    fragment that leaves never leaves its colour behind;
 *  - the merged table is compared with the installed one: same = nothing stored; same keys = the values are
 *    written in place into the user CopIns and the hardware lists after PCP_MARK (as rbCopper's poke, so a
 *    foreign RethinkDisplay keeps them); else a new list, stored under Forbid only when the ViewPort still holds
 *    the registry's list (a foreign UCopIns is never overwritten: we yield), then one RethinkDisplay;
 *  - the last client out puts back the UCopIns found at the first install and frees the registry; pcpDrop is that
 *    for a closed screen, never touching its ViewPort or list;
 *  - version 7: an entry with PCP_HOLD keeps its colour past its line, until the slot's next entry on the register
 *    (an overlay plane's pens: MOVEs per text row, not per scanline); one slot may own an overlay band (pcpBand:
 *    BPLCON0's depth and one plane pointer on its lines); and the last-owner rule for lists (pcpRetire): the
 *    registry frees a list only when it took it off UCopIns itself, a list lost to another program is blanked in
 *    place and kept, so a program that saved it restores nothing visible and never freed memory.
 * Slots are taken and given back under Forbid, so a client never waits on the semaphore of a registry that is
 * going away; fragments, lists and the table are touched only while holding the semaphore. No statics: Super
 * Type's command and its follower share this seglist and may be two clients.
 * An entry at h > 0 is put back by its own client: PCP_REST (version 4) has the merge write the line's h 0 colour
 * there (another fragment's line-wide colour, else the base). shortcut: a colour another fragment set at h > 0
 * earlier on that line is not restored (no client needs it; resolve per h if one does). Strips (option D): entries on one line h
 * PCP_MOVE apart get one WAIT and back-to-back MOVEs (pcpWait); the repeated strip rows are not shared (coprep).
 * A put-back run whose MOVEs would cover another fragment's WAITs on that line goes after that fragment's last such
 * entry (Super Type's picture edge and Happy Cursor's rainbow band on one line: the band keeps its width).
 */
#ifdef PCP_HOST
typedef unsigned short UWORD; typedef short WORD; typedef int LONG; typedef unsigned int ULONG;
#else
#include <exec/exec.h>
#include <exec/semaphores.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#endif
#include "piccopper.h"

WORD pcpGrab(const struct PcpSlot *s)
{
    WORD k;
    for (k = 0; k < PCP_SLOTS; k++) if (!s[k].owner) return k;
    return -1;
}

/* pointer walks here and below, not LONG indices: on the 68000 every e[i] of the 10-byte entry is a 32-bit multiply
   (three mulu.w); A500, 11600 entries: build 14.3 s with indices */
/* d not NULL: also copy each entry to d (pcpSet's first fill of a fresh buffer: one pass, no CopyMem, A500 W192) */
static WORD vcopy(const struct PcpEnt *e, LONG n, struct PcpEnt *d)
{
    const struct PcpEnt *p, *pe;
    WORD l, pl = 0;   /* the entry before in registers, not p[-1] reloads (A500 W189); 0, 0, 0 passes entry 0, not line < 0 */
    UWORD h, r, lo, ph = 0, pr = 0;
    if (n < 0 || (n && !e)) return 0;
    for (p = e, pe = e + n; p < pe; p++) {
        l = p->line; h = p->h; r = p->reg; lo = p->lo;
        if (l < pl || (l == pl && (h < ph || (h == ph && r <= pr)))) return 0;
        if (((UWORD)(r - 0x180) & 0xffc1) || h > 0xe2) return 0;   /* an even colour register 0x180..0x1be in one test */
        if (lo == PCP_REST) { if (!h) return 0; }   /* branches, not a ?: value: vbcc kept pe on the stack for it */
        else if ((lo & ~PCP_HOLD) && (lo & 0xd000) != PCP_LO) return 0;   /* PCP_HOLD alone or with the nibbles */
        pl = l; ph = h; pr = r;
        if (d) { d->line = l; d->h = h; d->reg = r; d->val = p->val; d->lo = lo; d++; }
    }
    return 1;
}

WORD pcpValid(const struct PcpEnt *e, LONG n) { return vcopy(e, n, 0); }

static WORD lines(const struct PcpFrag *f)
{
    LONG i;
    WORD n = 0;
    for (i = 0; i < f->n; i++) if (!i || f->e[i].line != f->e[i - 1].line) n++;
    return n;
}

/* version 7 holds: m the registers a PCP_HOLD entry holds (the colour stays past its line), with the value, lo,
   rank, fragment and entry it came from; late: registers whose entry the line budget cut while a hold was on or
   began (the next line's base gives them the held value or stock).
   shortcut: two slots holding one register: the lower's hold is forgotten, split per slot if a client needs it */
struct PcpHold { ULONG m, late; UWORD v[32], l[32]; LONG r[32]; WORD f[32]; const struct PcpEnt *s[32]; };

/* fragment frag (rank) has entry a: a PCP_HOLD starts or replaces the hold, the holder's next entry ends it */
static void see(struct PcpHold *h, const struct PcpEnt *a, WORD frag, LONG rank)
{
    WORD k = (a->reg - 0x180) >> 1;
    ULONG bit = 1UL << k;
    if (a->lo & PCP_HOLD) {
        if (!(h->m & bit) || rank >= h->r[k]) { h->m |= bit; h->v[k] = a->val; h->l[k] = a->lo; h->r[k] = rank; h->f[k] = frag; h->s[k] = a; }
    } else if ((h->m & bit) && h->f[k] == frag) h->m &= ~bit;
}

/* S: the fragment entry the value came from (NULL: the base), for pcpFill */
#define PUT(L, H, R, V, O, S) do { if (q >= qe) return -1; q->line = (L); q->h = (H); q->reg = (R); \
    q->val = (V); q->lo = (O); if (src) src[o] = (S); q++; o++; } while (0)

/* the base at h 0 of line L for every register in mask m: the stock colour (an entry there would have won it),
   or the value a PCP_HOLD entry holds there (hd, lm of the caller) */
#define BASE(L, MM) do { ULONG m_ = (MM); WORD b_; for (b_ = 0; m_; b_++, m_ >>= 1) if (m_ & 1) { \
    if (hd.m >> b_ & 1) PUT(L, 0, 0x180 + 2 * b_, hd.v[b_], hd.l[b_] & lm, hd.s[b_]); \
    else PUT(L, 0, 0x180 + 2 * b_, stock[b_], aga && slo ? slo[b_] : 0, 0); } } while (0)

/* where fragment w's put-back run at its (line, h) goes: past every other fragment's entry on that line that the
   run's MOVEs would still be busy over (its WAIT would pass late and the band it draws get no width), else h.
   shortcut: counts 4 MOVEs per entry on AGA (a LOCT pair) even when the colour needs none, a little late at worst */
static UWORD after(const struct PcpEnt **i, const struct PcpEnt **ie, WORD nf, WORD w, WORD aga)
{
    const struct PcpEnt *p;
    WORD L = i[w]->line, k;
    UWORD t = i[w]->h, o, run = 0;
    for (p = i[w]; p < ie[w] && p->line == L && p->h == t; p++) if (p->lo == PCP_REST) run += PCP_MOVE * (aga ? 4 : 1);
    do {
        o = t;
        for (k = 0; k < nf; k++) if (k != w)
            for (p = i[k]; p < ie[k] && p->line == L; p++) if (p->h > t && p->h < t + run) t = p->h;
    } while (t != o);
    return t;
}

/* pcpMerge wrap: 1 when a's put-back run (every PCP_REST of a's fragment e..ee at a's line and h), placed at t,
   would end past PCP_WRAPH. 4 MOVEs per entry on AGA, as after() */
static WORD late(const struct PcpEnt *e, const struct PcpEnt *ee, const struct PcpEnt *a, UWORD t, WORD aga)
{
    const struct PcpEnt *p = a;
    while (p > e && p[-1].line == a->line && p[-1].h == a->h) p--;
    for (; p < ee && p->line == a->line && p->h == a->h; p++) if (p->lo == PCP_REST) t += PCP_MOVE * (aga ? 4 : 1);
    return t > PCP_WRAPH;
}

#define AT(k) (i[k] < ie[k] ? i[k] : (const struct PcpEnt *)0)
#define KEY(k) (AT(k) && AT(k)->line == L && AT(k)->h == H)
/* the helpers below keep pcpMerge under vbcc's 30 optimizer passes (warning 172, an error in vtcon's build) */
static void nextKey(const struct PcpEnt **i, const struct PcpEnt **ie, WORD nf, WORD *pl, UWORD *ph)
{
    WORD k, L = 0x7fff;
    UWORD H = 0xffff;
    for (k = 0; k < nf; k++)
        if (AT(k) && (AT(k)->line < L || (AT(k)->line == L && AT(k)->h < H))) { L = AT(k)->line; H = AT(k)->h; }
    *pl = L; *ph = H;
}

/* the lowest register at (L, H), 0xffff when none */
static UWORD lowReg(const struct PcpEnt **i, const struct PcpEnt **ie, WORD nf, WORD L, UWORD H)
{
    UWORD r = 0xffff;
    WORD k;
    for (k = 0; k < nf; k++) if (KEY(k) && AT(k)->reg < r) r = AT(k)->reg;
    return r;
}

/* of the fragments holding register r at (L, H), the highest rank (class, then fewest lines; the first on a tie) */
static WORD winner(const struct PcpEnt **i, const struct PcpEnt **ie, const LONG *rk, WORD nf, WORD L, UWORD H, UWORD r)
{
    WORD k, w = -1;
    for (k = 0; k < nf; k++) if (KEY(k) && AT(k)->reg == r && (w < 0 || rk[k] > rk[w])) w = k;
    return w;
}

/* line L's MOVE budget: over PCP_LINEMOVES, every fragment below the highest class on the line skips the line (1
   when any did): a late line delays every WAIT after it, so the picture slants (W226: console pens on each picture
   line). shortcut: counts 4 MOVEs per entry on AGA (as after) and drops whole lower-class lines, not just enough of
   them; depends on the keys only, so pcpFill's fast path keeps the same drops */
static WORD budget(const struct PcpEnt **i, const struct PcpEnt **ie, const struct PcpFrag *f, WORD nf, WORD L, WORD aga,
                   struct PcpHold *hd, const LONG *rk)
{
    const struct PcpEnt *p;
    LONG c = 0;
    ULONG bit, was;
    WORD k, hi = 0, cut = 0;
    for (k = 0; k < nf; k++)
        for (p = i[k]; p < ie[k] && p->line == L; p++) { c += aga ? 4 : 1; if ((WORD)f[k].cls > hi) hi = (WORD)f[k].cls; }
    if (!hi || c <= PCP_LINEMOVES) return 0;
    for (k = 0; k < nf; k++) if ((WORD)f[k].cls < hi) while (AT(k) && AT(k)->line == L) {
        /* a cut entry still starts or ends its hold; the screen follows one line late, through the next base */
        bit = 1UL << ((AT(k)->reg - 0x180) >> 1); was = hd->m;
        see(hd, AT(k), k, rk[k]);
        if ((was | hd->m) & bit) hd->late |= bit;
        i[k]++; cut = 1;
    }
    return cut;
}

static void skipReg(const struct PcpEnt **i, const struct PcpEnt **ie, WORD nf, WORD L, UWORD H, UWORD r,
                    struct PcpHold *hd, const LONG *rk)
{
    WORD k;
    for (k = 0; k < nf; k++) if (KEY(k) && AT(k)->reg == r) {
        if (hd->m || (AT(k)->lo & PCP_HOLD)) see(hd, AT(k), k, rk[k]);   /* a losing entry holds too */
        i[k]++;
    }
}

/* one()'s common entries: from a, the run on a's line at h > 0 and not PCP_REST, one output entry each. A function
   of its own so vbcc keeps the walk in registers (A500 W192, 10672 picture entries: one() 1.12 s with every entry
   through one()'s general path). Returns the entries done, -1 when out is full */
static LONG run(const struct PcpEnt *a, const struct PcpEnt *ae, struct PcpEnt *q, const struct PcpEnt *qe,
                const struct PcpEnt **sp, UWORD lm, ULONG *pm)
{
    ULONG m = *pm;
    LONG n = 0;
    WORD cl = a->line;
    UWORD r;
    do {
        if (q >= qe) return -1;
        r = a->reg;
        q->line = cl; q->h = a->h; q->reg = r; q->val = a->val; q->lo = a->lo & lm; q++; n++;
        if (sp) *sp++ = a;
        m |= 1UL << ((r - 0x180) >> 1);
        a++;
    } while (a < ae && a->line == cl && a->h && !(a->lo & (PCP_REST | PCP_HOLD)));
    *pm = m;
    return n;
}

/* pcpMerge of one fragment: every key is its own, so no rank, budget, holder or after() to resolve; one pass over
   the entries (A500, 11600 picture entries: 19.4 s through the general loop's helpers). Same output (pcptest) */
static LONG one(const struct PcpFrag *f, const UWORD *stock, const UWORD *slo, WORD aga, struct PcpEnt *out, LONG max,
                const struct PcpEnt **src, WORD wrap)
{
    const struct PcpEnt *a, *ae = f->e + f->n, *zs[32];
    struct PcpEnt *q = out, *qe = out + max;
    LONG o = 0;
    WORD k, cl = -1;
    ULONG m = 0, due = 0, z = 0, bit;   /* m: what line cl set; due: what the line before set (base here); z: set at h 0 */
    UWORD zv[32], zl[32], lm = aga ? (UWORD)~PCP_HOLD : 0;
    struct PcpHold hd;
    hd.m = 0;
    for (a = f->e; a < ae; ) {
        if (a->line != cl) {
            if (due) BASE(cl, due & ~z);   /* line cl had h 0 entries only */
            if (m && cl + 1 < a->line) { BASE(cl + 1, m); m = 0; }
            due = m; m = 0; z = 0; cl = a->line;
        }
        if (due && a->h) { BASE(cl, due & ~z); due = 0; }
        if (a->h && !hd.m && !(a->lo & (PCP_REST | PCP_HOLD))) {   /* the common entry: a strip colour inside the line */
            LONG n = run(a, ae, q, qe, src ? src + o : 0, lm, &m);
            if (n < 0) return -1;
            a += n; q += n; o += n;
            continue;
        }
        k = (a->reg - 0x180) >> 1; bit = 1UL << k;
        see(&hd, a, 0, 0);
        if (a->lo == PCP_REST) {
            if (cl == wrap && late(f->e, ae, a, a->h, aga)) { m |= bit; a++; continue; }   /* pcpMerge wrap: base next line */
            if (!(z & bit)) {   /* back at the base: no base due on the next line */
                PUT(cl, a->h, a->reg, stock[k], aga && slo ? slo[k] : 0, 0);
                m &= ~bit;
                a++;
                continue;
            }
            PUT(cl, a->h, a->reg, zv[k], zl[k], zs[k]);
        } else {   /* h 0, or h > 0 while a hold is on or begins */
            PUT(cl, a->h, a->reg, a->val, a->lo & lm, a);
            if (!a->h) { z |= bit; zv[k] = a->val; zl[k] = a->lo & lm; zs[k] = a; }
        }
        if (a->lo & PCP_HOLD) m &= ~bit; else m |= bit;   /* held: no base on the next line */
        a++;
    }
    if (due) BASE(cl, due & ~z);
    if (m) BASE(cl + 1, m);
    return o;
}

LONG pcpMerge(const struct PcpFrag *f, WORD nf, const UWORD *stock, const UWORD *slo, WORD aga, struct PcpEnt *out,
              LONG max, const struct PcpEnt **src, WORD wrap)
{
    /* pointers, not LONG indices: on the 68000 every e[i] / out[o] is a 32-bit multiply call, and AT() runs about
       20 times per entry (A500: 528 entries 0.68 s with indices, 0.36 s with pointers) */
    const struct PcpEnt *i[PCP_SLOTS], *ie[PCP_SLOTS];
    struct PcpEnt *q = out, *qe = out + max;
    LONG o = 0;   /* the count: q - out is a divide, no __divs in this link */
    WORD k, w, L, cl = -1;
    ULONG m = 0, due = 0, g, b, z = 0, d = 0, hm = 0, hx = 0;   /* hx: hm bits held by an h > 0 entry */
      /* z: the registers an entry set at h 0 of line cl, colour in zv/zl */
    UWORD H, r, zv[32], zl[32], v, lo, t = 0, dh = 0, dv[32], dl[32];   /* d: put-backs moved to h dh of line cl */
    LONG rk[PCP_SLOTS], zr[32], hr[32];   /* rank per fragment; of the h 0 winner of register k; of its holder (hm) */
    const struct PcpEnt *a, *sv, *zs[32], *ds[32];   /* the entries zv and dv came from (NULL: the base) */
    struct PcpHold hd;
    UWORD lm = aga ? (UWORD)~PCP_HOLD : 0;
    if (nf > PCP_SLOTS) return -1;
    if (nf == 1) return one(f, stock, slo, aga, out, max, src, wrap);
    for (k = 0; k < nf; k++) { i[k] = f[k].e; ie[k] = f[k].e + f[k].n; rk[k] = ((LONG)f[k].cls << 15) + 0x7fff - lines(&f[k]); }
    hd.m = hd.late = 0;
    for (;;) {
        nextKey(i, ie, nf, &L, &H);
        if (L != cl && L != 0x7fff && budget(i, ie, f, nf, L, aga, &hd, rk)) nextKey(i, ie, nf, &L, &H);
        if (d && (L != cl || H > dh)) {   /* the moved put-backs, after the other fragment's entries at dh */
            for (k = 0; k < 32; k++) if (d >> k & 1) PUT(cl, dh, 0x180 + 2 * k, dv[k], dl[k], ds[k]);
            d = 0; dh = 0;
        }
        if (L == 0x7fff) break;
        if (L != cl) {   /* a new line: m (what line cl set) is due for the base here, or on cl + 1 after a gap */
            if (m && cl + 1 < L) { BASE(cl + 1, m); m = 0; }
            due = m; m = hd.late; hd.late = 0; z = 0; hm = hx = 0; cl = L;
        }
        if (due && H) { BASE(L, due); due = 0; }   /* nothing at h 0 on this line: the base comes first */
        g = b = 0; t = 0;
        for (;;) {   /* the registers at (L, H), lowest first; per register the highest-ranked fragment */
            r = lowReg(i, ie, nf, L, H);
            if (r == 0xffff) break;
            w = winner(i, ie, rk, nf, L, H, r);
            a = AT(w); k = (r - 0x180) >> 1;
            if (a->lo == PCP_REST && hx >> k & 1 && hr[k] > rk[w]) {
                /* a higher fragment's h > 0 colour holds the register (a band end inside the picture): it puts back */
            } else if (a->lo == PCP_REST && L == wrap && late(f[w].e, ie[w], a, t ? t : (t = after(i, ie, nf, w, aga)), aga)) {
                /* beam line 255 (pcpMerge wrap): left out; g keeps k and b does not, so the base comes on the next line */
            } else if (a->lo == PCP_REST) {   /* h > 0 (pcpValid): the colour h 0 of this line gave the register */
                hx &= ~(1UL << k);
                if (z >> k & 1) hr[k] = zr[k]; else hm &= ~(1UL << k);   /* the h 0 winner holds it again */
                if (z >> k & 1) {   /* another slot's held colour is the base: no base due on the next line either */
                    v = zv[k]; lo = zl[k]; sv = zs[k];
                    if (hd.m >> k & 1 && sv == hd.s[k] && hd.f[k] != w) b |= 1UL << k;
                } else {
                    b |= 1UL << k;   /* back at the base: no base due on the next line */
                    if (hd.m >> k & 1 && hd.f[k] != w) { v = hd.v[k]; lo = hd.l[k] & lm; sv = hd.s[k]; }   /* held below */
                    else { v = stock[k]; lo = aga && slo ? slo[k] : 0; sv = 0; }
                }
                if (!t) t = after(i, ie, nf, w, aga);
                if (t > H) { d |= 1UL << k; dv[k] = v; dl[k] = lo; ds[k] = sv; if (t > dh) dh = t; }
                else PUT(L, H, r, v, lo, sv);
            } else if (!H || !(hm >> k & 1) || rk[w] >= hr[k]) {   /* a higher holder's colour wins the line */
                PUT(L, H, r, a->val, a->lo & lm, a);
                hm |= 1UL << k; hr[k] = rk[w];
                if (H) hx |= 1UL << k;
                if (!H) { z |= 1UL << k; zv[k] = a->val; zl[k] = a->lo & lm; zr[k] = rk[w]; zs[k] = a; }
                if (a->lo & PCP_HOLD) b |= 1UL << k;   /* held: no base on the next line */
            }
            g |= 1UL << k;
            skipReg(i, ie, nf, L, H, r, &hd, rk);
        }
        if (due) { BASE(L, due & ~g); due = 0; }   /* H == 0: what the last line set and h 0 here does not */
        m = (m | g) & ~b;
    }
    if (m) BASE(cl + 1, m);
    return o;
}
#undef KEY
#undef AT

void pcpFill(struct PcpEnt *t, const struct PcpEnt *const *src, LONG tn, const UWORD *stock, const UWORD *slo, WORD aga)
{
    const struct PcpEnt *p;
    WORD k;
    for (; tn > 0; tn--, t++, src++) {
        k = (t->reg - 0x180) >> 1;
        if ((p = *src) != 0) { t->val = p->val; t->lo = aga ? p->lo & ~PCP_HOLD : 0; }
        else { t->val = stock[k]; t->lo = aga && slo ? slo[k] : 0; }
    }
}

/* pcpSet's colour-only pass (W210): 1 when e has a's line, h, reg and PCP_REST at every index (pcpSame) and every
   other lo is 0 or PCP_LO | 12 bits: then pcpValid(e) holds too, a's keys being valid. 0: neither said, the caller
   checks e with pcpValid. One walk instead of pcpValid's and pcpSame's (A1200 CARRIERS band, ~950 entries a frame) */
WORD pcpKeep(const struct PcpEnt *a, const struct PcpEnt *e, LONG n)
{
    UWORD lo;
    for (; n > 0; n--, a++, e++) {
        if (a->line != e->line || a->h != e->h || a->reg != e->reg) return 0;
        lo = e->lo;
        if (a->lo == PCP_REST) { if (lo != PCP_REST) return 0; }
        else if (lo == PCP_REST || ((a->lo ^ lo) & PCP_HOLD) || ((lo & ~PCP_HOLD) && (lo & 0xd000) != PCP_LO)) return 0;
    }
    return 1;
}

/* the fast path's table in one walk (W210): t gets a's keys and pcpFill's values, and the result is
   pcpDiff(a, tn, t, tn), as CopyMem + pcpFill + pcpDiff gave */
WORD pcpRefill(const struct PcpEnt *a, struct PcpEnt *t, const struct PcpEnt *const *src, LONG tn, const UWORD *stock,
               const UWORD *slo, WORD aga)
{
    const struct PcpEnt *p;
    UWORD v, lo;
    WORD k, d = PCP_SAME;
    for (; tn > 0; tn--, a++, t++, src++) {
        k = (a->reg - 0x180) >> 1;
        if ((p = *src) != 0) { v = p->val; lo = aga ? p->lo & ~PCP_HOLD : 0; }
        else { v = stock[k]; lo = aga && slo ? slo[k] : 0; }
        t->line = a->line; t->h = a->h; t->reg = a->reg; t->val = v; t->lo = lo;
        if (lo != a->lo) { if (!lo || !a->lo) d = PCP_HEAVY; else if (d == PCP_SAME) d = PCP_LIGHT; }   /* equal: the usual case, two tests */
        else if (v != a->val && d == PCP_SAME) d = PCP_LIGHT;
    }
    return d;
}

WORD pcpSame(const struct PcpEnt *a, const struct PcpEnt *b, LONG n)
{
    for (; n > 0; n--, a++, b++)
        if (a->line != b->line || a->h != b->h || a->reg != b->reg || (a->lo == PCP_REST) != (b->lo == PCP_REST)
            || ((a->lo ^ b->lo) & PCP_HOLD)) return 0;
    return 1;
}

WORD pcpDiff(const struct PcpEnt *a, LONG an, const struct PcpEnt *b, LONG bn)
{
    WORD d = PCP_SAME;
    if (an != bn) return PCP_HEAVY;
    for (; an > 0; an--, a++, b++) {
        if (a->line != b->line || a->h != b->h || a->reg != b->reg || !a->lo != !b->lo) return PCP_HEAVY;
        if (a->val != b->val || a->lo != b->lo) d = PCP_LIGHT;
    }
    return d;
}

/* pcpWait and pcpIns on entry p (first: the table's entry 0), for the walks in pcpCount and build */
#define WAITS(p, at) ((p)->line != (p)[-1].line || ((p)->h != (p)[-1].h && (p)->h != (at)))   /* p is not entry 0 */
static WORD wait1(const struct PcpEnt *p, WORD first, UWORD *at)
{
    WORD w = first || WAITS(p, *at);
    if (w) *at = p->h;
    *at += PCP_MOVE * (1 + first + (p->lo ? 3 : 0));   /* entry 0 has PCP_MARK before it */
    return w;
}

#define INS(O, A, V) do { c[n].op = (O); c[n].a = (A); c[n].v = (V); n++; } while (0)

static WORD ins1(const struct PcpEnt *p, WORD first, UWORD b, UWORD bm, WORD m0, WORD m1, UWORD *at, struct PcpCop *c)
{
    WORD n = 0, in = p->line >= m0 && p->line <= m1;
    if (wait1(p, first, at)) INS(0, p->line, p->h);
    if (first) INS(1, 0x1fe, PCP_MARK);
    if (!first && p->line > m1 && p[-1].line >= m0 && p[-1].line <= m1) { INS(1, 0x106, b); *at += PCP_MOVE; }
    INS(1, p->reg, p->val);
    if (p->lo) {
        INS(1, 0x106, (in ? bm : b) | 0x200);
        INS(1, p->reg, p->lo & 0xfff);
        INS(1, 0x106, in ? bm : b);
    }
    return n;
}
#undef INS

WORD pcpWait(const struct PcpEnt *t, LONG i, UWORD *at) { return wait1(t + i, !i, at); }

WORD pcpIns(const struct PcpEnt *t, LONG i, UWORD b, UWORD bm, WORD m0, WORD m1, UWORD *at, struct PcpCop *c)
{
    return ins1(t + i, !i, b, bm, m0, m1, at, c);
}

WORD pcpRange(const struct PcpSlot *s, UWORD b, UWORD *bm, WORD *m0, WORD *m1)
{
    WORD k;
    *bm = b; *m0 = 1; *m1 = 0;
    for (k = 0; k < PCP_SLOTS; k++)
        if (s[k].owner && s[k].spres && s[k].n) {
            *bm = (b & ~0xc0) | (s[k].spres & 0xc0); *m0 = s[k].e[0].line; *m1 = s[k].e[s[k].n - 1].line;
            return 1;
        }
    return 0;
}

/* ins1's count without building the instructions (A500, 11600 entries: 3.1 s through ins1) */
LONG pcpCount(const struct PcpEnt *t, LONG tn)
{
    const struct PcpEnt *p, *pe = t + tn;
    LONG n = 1;   /* the end */
    UWORD at = 0;
    if (!tn) return n;
    wait1(t, 1, &at);
    n += t->lo ? 6 : 3;   /* WAIT, PCP_MARK, MOVE, the LOCT three */
    WORD l, pl = t->line;   /* WAITS with the entry before in registers */
    UWORD h, ph = t->h;
    for (p = t + 1; p < pe; p++, pl = l, ph = h) {
        l = p->line; h = p->h;
        if (l != pl || (h != ph && h != at)) { at = h; n++; }
        if (p->lo) { at += 4 * PCP_MOVE; n += 4; } else { at += PCP_MOVE; n++; }
    }
    return n;
}

WORD pcpOurs(const void *ucop, const void *list) { return !ucop || ucop == list; }

WORD pcpJoin(UWORD version, const void *svp, const void *vp, const struct PcpSlot *s)
{
    return version == PCP_VERSION && svp && svp == vp ? pcpGrab(s) : -1;
}

WORD pcpBandOf(const struct PcpSlot *s)
{
    WORD k;
    for (k = 0; k < PCP_SLOTS; k++) if (s[k].owner && s[k].bn) return k;
    return -1;
}

UWORD pcpBpl0(UWORD base, UWORD d) { return (base & ~0x7010) | (d + 1 > 7 ? 0x0010 : (d + 1) << 12); }

#ifdef COPPER_WAIT
WORD pcpMarked(const void *ins, LONG n)
{
    const struct CopIns *ci = ins;
    return ci && n > 1 && (ci[1].OpCode & 3) == COPPER_MOVE && (ci[1].DESTADDR & 0x1fe) == 0x1fe
        && (UWORD)ci[1].DESTDATA == PCP_MARK;
}

WORD pcpKept(const void *ins, LONG n)
{
    const struct CopIns *ci = ins;
    return n == 4 && pcpMarked(ins, n) && (ci[2].OpCode & 3) == COPPER_MOVE && (ci[2].DESTADDR & 0x1fe) == 0x1fe
        && (UWORD)ci[2].DESTDATA == PCP_KEPT;
}

/* the last-owner rule (version 7, W240): the registry frees its list only when it took it off UCopIns itself
   (pcpOurs: UCopIns was the list, or NULL). Else another program's list is on the ViewPort and that program may
   have saved ours to put back later (Super Type's own effects do): the list stays allocated and is blanked in
   place (WAIT, PCP_MARK, PCP_KEPT, the end), so a put-back shows no colours and a registry that finds it on
   UCopIns takes it over (pcpMarked) and frees it (pcpKept). Call under Forbid.
   shortcut: a lost list nobody puts back stays allocated (about 30 KB once); a program that still holds a kept list
   after a registry freed it restores freed memory (two savers nested out of order: not seen) */
WORD pcpRetire(void *ins, WORD *n, const void *ucop, const void *list)
{
    struct CopIns *ci = ins;
    if (pcpOurs(ucop, list)) return 1;
    if (*n >= 4 && pcpMarked(ins, *n)) {
        ci[2] = ci[1]; ci[2].DESTDATA = PCP_KEPT;
        ci[3] = ci[*n - 1];   /* the end */
        *n = 4;
    }
    return 0;
}

/* copFill (graphics/copper.h present; pcptest gives it a host copy): write copper instructions straight into a UCopList's CopIns, from two templates graphics.library made.
   The caller lets the library build the first WAIT and the first MOVE (CWAIT/CMOVE, so the encoding is the
   library's own on 1.3 through 3.x and AGA), then passes them with the inputs it gave: every later instruction is
   a copy of its template with each field moved by the same amount its input moved (the library stores the beam
   position and the register linearly, whatever base it adds). c[k].op 0 is a WAIT (a = line, v = h), 1 a MOVE
   (a = register offset, v = value), as PcpCop. Entries p up to pe (never the table's entry 0; at as ins1 left it after
   the entry before p) become ins1's instructions, written in place: one pass, no PcpCop buffer and no call per entry
   (A500, 11600 entries: 5.1 s through ins1 and a copFill per entry). Returns n; the caller advances CopPtr and Count
   by it and must have sized the list (UCopperListInit, pcpCount) for it. Replaces two library calls per instruction
   (CMove/CWait plus CBump). Every field of a CopIns is written (OpCode and both words of the union), as *d = *mt. */
#define MV(A, V) do { d->OpCode = mo; d->DESTADDR = (A); d->DESTDATA = (V); d++; n++; } while (0)
static LONG copFill(struct CopIns *d, const struct CopIns *wt, WORD wv, WORD wh, const struct CopIns *mt, UWORD ma,
                    const struct PcpEnt *p, const struct PcpEnt *pe, UWORD b, UWORD bm, WORD m0, WORD m1, UWORD at)
{
    WORD bv = wt->VWAITPOS - wv, bh = wt->HWAITPOS - wh, ba = mt->DESTADDR - (WORD)ma, wo = wt->OpCode, mo = mt->OpCode;
    WORD r106 = 0x106 + ba, x, l, pl = p[-1].line, sp = m0 <= m1;   /* sp: a SPRES range (else its test never holds) */
    UWORD h, ph = p[-1].h;   /* WAITS with the entry before in registers */
    LONG n = 0;   /* a count, not d - start: that is a divide by 6 */
    for (; p < pe; p++, pl = l, ph = h) {
        l = p->line; h = p->h;
        if (l != pl || (h != ph && h != at)) { at = h; d->OpCode = wo; d->VWAITPOS = l + bv; d->HWAITPOS = h + bh; d++; n++; }
        at += p->lo ? 4 * PCP_MOVE : PCP_MOVE;
        if (sp && l > m1 && pl >= m0 && pl <= m1) { MV(r106, b); at += PCP_MOVE; }
        MV(p->reg + ba, p->val);
        if (p->lo) {
            x = p->line >= m0 && p->line <= m1 ? bm : b;
            MV(r106, x | 0x200); MV(p->reg + ba, p->lo & 0xfff); MV(r106, x);
        }
    }
    return n;
}
#undef MV
#endif

#ifndef PCP_HOST
static struct UCopShare *share(void)
{
    struct UCopShare *s;
    Forbid(); s = (struct UCopShare *)FindPort(PCP_PORT); Permit();
    return s && s->version == PCP_VERSION ? s : NULL;   /* another version's layout is never read past version */
}

static void freeList(struct UCopList *u)
{
    if (u) { FreeCopList(u->FirstCopList); FreeMem(u, sizeof(*u)); }
}

/* the screen's own BPLCON3 (bank and LOCT bits cleared): from its display instructions, else the first BPLCON3
   move in the running hardware list, else the system default (Happy Cursor's copgeo.h bplcon3) */
static LONG scrReg(struct ViewPort *vp, UWORD reg, WORD hw)   /* -1: no MOVE to reg; hw: look in the hardware list too */
{
    struct CopList *cl;
    struct cprlist *h = hw && GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
    WORD i;
    for (cl = vp->DspIns; cl; cl = cl->Next)
        for (i = 0; i < cl->Count; i++)
            if (!(cl->CopIns[i].OpCode & 3) && (cl->CopIns[i].DESTADDR & 0x1fe) == reg)
                return (UWORD)cl->CopIns[i].DESTDATA;
    if (h) for (i = 0; i < h->MaxCount; i++)
        if ((h->start[2 * i] & 0x1ff) == reg) return h->start[2 * i + 1];
    return -1;
}

static UWORD bc3(struct ViewPort *vp)
{
    LONG v = scrReg(vp, 0x106, 1);
    return v < 0 ? 0x0c00 : (UWORD)v & ~0xe200;
}

/* the screen's own BPLCON0, for the overlay band: from its display instructions (the hardware list's first one is
   the blank line above the screens), else from its depth and modes */
static UWORD bc0(struct ViewPort *vp)
{
    LONG v = scrReg(vp, 0x100, 0);
    if (v >= 0) return (UWORD)v;
    return pcpBpl0(0x0200 | (vp->Modes & (HIRES | LACE)), vp->RasInfo->BitMap->Depth - 1) | GfxBase->system_bplcon0;
}

WORD pcpRes(struct ViewPort *vp, WORD *diw)
{
    struct CopList *cl = vp->DspIns;
    struct CopIns *ci;
    WORD i;
    *diw = 0x81;
    if (cl && (ci = cl->CopIns))
        for (i = 0; i < cl->Count; i++, ci++)
            if ((ci->OpCode & 3) == COPPER_MOVE && (ci->DESTADDR & 0x1fe) == 0x08e) { *diw = (WORD)(ci->DESTDATA & 0xff); break; }
    return vp->Modes & 0x20 ? 2 : vp->Modes & HIRES ? 1 : 0;   /* 0x20: SUPERHIRES (V36 headers) */
}

/* the list from the table: a WAIT per (line, h) unless the copper reaches h by itself (pcpWait: strips), PCP_MARK
   before the first entry, a MOVE per entry and for an entry with lo the LOCT pair (BPLCON3 LOCT=1, the low
   nibbles, BPLCON3 back) as Happy Cursor's rbCopper; about 1000 entries for option B, 11520 instructions for a
   640x256 strip picture */
static WORD marked(const struct UCopList *u)
{
    return u && u->FirstCopList && pcpMarked(u->FirstCopList->CopIns, u->FirstCopList->Count);
}

/* a list pcpRetire blanked and kept, put back on UCopIns by the program that saved it: ours to free */
static WORD kept(const struct UCopList *u)
{
    return u && u->FirstCopList && pcpKept(u->FirstCopList->CopIns, u->FirstCopList->Count);
}

/* pcpRetire on list u, ucop the ViewPort's UCopIns before the registry's store: 1 free it, 0 it stays (blanked) */
static WORD retire(struct UCopList *u, const struct UCopList *ucop)
{
    WORD r;
    if (!u || !u->FirstCopList) return 1;
    Forbid(); r = pcpRetire(u->FirstCopList->CopIns, &u->FirstCopList->Count, ucop, u); Permit();
    return r;
}

/* UCopIns is the registry's to set: NULL, its own list, or a dead registry's list (W233: a registry whose last
   client left through pcpDrop on a live screen forgets its list and leaves it on UCopIns; every later registry
   yielded to it for good; version 7: also a list pcpRetire kept, put back by its saver).
   shortcut: a dead registry's list without PCP_KEPT is not freed (about 30 KB once; a version 6 registry may have
   freed it already, and pcpDrop cannot tell a live screen from a closed one) */
static WORD ours(const struct UCopShare *s) { return pcpOurs(s->vp->UCopIns, s->list) || marked(s->vp->UCopIns); }

static struct UCopList *build(struct UCopShare *s, const struct PcpEnt *t, LONG tn)
{
    struct UCopList *u;
    struct PcpCop c[7];
    const struct PcpEnt *p, *q, *pe = t + tn;
    const struct PcpSlot *bs;
    UWORD b = 0, bm = 0, at = 0, b0 = 0;
    WORD k, n, m0 = 1, m1 = 0, y0 = 0, y1 = -1, on = 0;
    k = pcpBandOf(s->slot);   /* the overlay band, as commit compares it */
    bs = k < 0 ? NULL : &s->slot[k];
    s->by = bs ? bs->by : 0; s->bn = bs ? bs->bn : 0; s->bd = bs ? bs->bd : 0; s->bpl = bs ? bs->bpl : 0;
    if (bs) { y0 = bs->by; y1 = y0 + bs->bn - 1; b0 = bc0(s->vp); }
    pcpRange(s->slot, 0, &s->bm, &s->m0, &s->m1);   /* the client's SPRES and lines, as commit compares them */
    for (p = t; p < pe; p++) if (p->lo) { b = bc3(s->vp); pcpRange(s->slot, b, &bm, &m0, &m1); break; }   /* merge left lo only on AGA */
    if (!(u = AllocMem(sizeof(*u), MEMF_PUBLIC | MEMF_CLEAR))) return NULL;
    if (!UCopperListInit(u, pcpCount(t, tn) + 3 + 8)) { FreeMem(u, sizeof(*u)); return NULL; }   /* + the SPRES restore, the band */
#define MV(A, V) CMOVE(u, *(UWORD *)(0xdff000 + (A)), V)
#define BANDON do { MV(0xe0 + 4 * s->bd, (UWORD)(s->bpl >> 16)); MV(0xe2 + 4 * s->bd, (UWORD)s->bpl); \
    MV(0x100, pcpBpl0(b0, s->bd)); } while (0)   /* the pointer first: before the line's fetch */
#define FILL(P, Q) do { LONG n2 = copFill(cl->CopPtr, w0, wv, wh, w0 + 1, 0x1fe, P, Q, b, bm, m0, m1, at); \
    cl->CopPtr += n2; cl->Count += n2; } while (0)
    if (tn) {   /* entry 0 (WAIT, PCP_MARK, ...) through the library: its WAIT and MOVE are copFill's templates */
        struct CopList *cl = u->CopList;
        struct CopIns *w0 = cl->CopPtr;
        WORD wv, wh;
        n = ins1(t, 1, b, bm, m0, m1, &at, c);   /* c[0] the WAIT, c[1] the PCP_MARK move at 0x1fe, then MOVEs */
        wv = c[0].a; wh = c[0].v;
        if (bs && y0 <= t->line) { wv = y0; wh = 0; on = 1; at -= PCP_MOVE; }   /* the band starts before entry 0 */
        CWAIT(u, wv, wh);
        MV(0x1fe, PCP_MARK);
        if (on) {
            BANDON;
            if (t->line > y1) { CWAIT(u, y1 + 1, 0); MV(0x100, b0); bs = NULL; }   /* and ends before it */
            CWAIT(u, c[0].a, c[0].v);
        }
        for (k = 2; k < n; k++) MV(c[k].a, c[k].v);
        /* the band's instructions go between the entries above, on and below its lines; the first entry after
           them is on a new line, so copFill starts it with a WAIT and at needs no carry.
           shortcut: no band without an entry in the table (no list then), a new pointer is a new list (poke it
           when a client scrolls by pointer), LACE gets one pointer for both fields */
        p = t + 1;
        if (bs && !on) {
            for (q = p; q < pe && q->line < y0; q++) ;
            FILL(p, q);
            CWAIT(u, y0, 0); BANDON;
            p = q;
        }
        if (bs) {
            for (q = p; q < pe && q->line <= y1; q++) ;
            FILL(p, q);
            CWAIT(u, y1 + 1, 0); MV(0x100, b0);   /* the screen's depth back on the line after */
            p = q;
        }
        FILL(p, pe);
    }
#undef FILL
#undef BANDON
#undef MV
    CEND(u);
    return u;
}

/* the hardware list words from the mark on, NULL when the mark is not there */
static UWORD *mark(struct cprlist *h, WORD *n)
{
    UWORD *w;
    WORD i;
    if (!h) return NULL;
    for (i = 0, w = h->start; i < h->MaxCount && w[0] != 0xffff; i++, w += 2)
        if (!(w[0] & 1) && (w[0] & 0x1fe) == 0x1fe && w[1] == PCP_MARK) { *n = h->MaxCount - i; return w; }
    return NULL;
}

/* the new values into the installed list: the user CopIns (a foreign RethinkDisplay keeps them) and the hardware
   lists from the mark on (as rbCopper's emit()). 0 when anything does not match: the caller builds anew. */
static WORD poke(struct UCopShare *s, const struct PcpEnt *t, LONG tn)
{
    struct View *av = GfxBase->ActiView;
    struct CopList *cl;
    struct CopIns *ci;
    UWORD *hw[2];
    WORD hn[2], l, p, ok, lace = (s->vp->Modes & LACE) != 0;
    UWORD v;
    LONG cn;
    const struct PcpEnt *q, *qe = t + tn;   /* a pointer walk: t[i] is a 32-bit multiply per use on the 68000 */
    if (!s->list || !av) return 0;
    Forbid();
    hw[0] = mark(av->LOFCprList, &hn[0]);
    hw[1] = lace ? mark(av->SHFCprList, &hn[1]) : NULL;
    ok = s->vp->UCopIns == s->list && hw[0] && (!lace || hw[1]);
    cl = s->list->FirstCopList; ci = cl->CopIns; cn = cl->Count;
    for (q = t; ok && q < qe; q++) for (p = 0; ok && p < (q->lo ? 2 : 1); p++) {   /* p 1: the LOCT half */
        v = p ? q->lo & 0xfff : q->val;
        while (cn > 0 && ((ci->OpCode & 3) != COPPER_MOVE || (ci->DESTADDR & 0x1fe) == 0x1fe
                          || (ci->DESTADDR & 0x1fe) < 0x180)) { ci++; cn--; }   /* BPLCON3, the band's BPLCON0 and pointer */
        if (cn <= 0 || (ci->DESTADDR & 0x1fe) != q->reg) { ok = 0; break; }
        ci->DESTDATA = v; ci++; cn--;
        for (l = 0; l < 2; l++) if (hw[l]) {
            while (hn[l] > 0 && ((hw[l][0] & 1) || (hw[l][0] & 0x1fe) != q->reg)) { hw[l] += 2; hn[l]--; }
            if (hn[l] <= 0) { ok = 0; break; }
            hw[l][1] = v; hw[l] += 2; hn[l]--;
        }
    }
    Permit();
    return ok;
}

static void dropSrc(struct UCopShare *s)
{
    if (s->src) FreeMem(s->src, s->tcap * sizeof(*s->src));
    s->src = NULL;
}

/* the base colours of registers 0..31 (stock, slo as pcpMerge takes them), read with GetRGB32/GetRGB4 only when
   the ColorMap's tables differ from the last read (W210: 32 GetRGB32 calls a frame cost the A1200 CARRIERS band).
   shortcut: a static cache, against this file's no-statics rule; safe as every caller holds the registry's s->sem
   (one registry, so both clients in this seglist share it) and the cache is keyed by the ColorMap and compared word
   by word with its ColorTable (and LowColorBits on a V39 ColorMap), the words GetRGB32/GetRGB4 read; an RTG patch
   that keeps colours outside the ColorMap would need the read every call */
static struct ColorMap *bCm;
static UWORD bN, bType, bTab[64], bStock[32], bSlo[32];
static void base(struct ColorMap *cm, UWORD *stock, UWORD *slo)
{
    const UWORD *ct = cm->ColorTable, *lc = cm->Type >= COLORMAP_TYPE_V39 ? cm->LowColorBits : NULL;
    UWORD n = cm->Count < 32 ? cm->Count : 32, *w;
    ULONG c, g[3];
    WORD k, j, same = cm == bCm && n == bN && cm->Type == bType;
    for (k = 0, w = bTab; k < n; k++, w++) { if (*w != ct[k]) { same = 0; *w = ct[k]; } }
    if (lc) for (k = 0, w = bTab + 32; k < n; k++, w++) { if (*w != lc[k]) { same = 0; *w = lc[k]; } }
    if (!same) {
        bCm = cm; bN = n; bType = cm->Type;
        for (k = 0; k < 32; k++) {   /* the base: 24-bit on V39 (an AGA pen's low nibbles come back too), else 12-bit */
            bSlo[k] = 0;
            if (GfxBase->LibNode.lib_Version < 39) { c = GetRGB4(cm, k); bStock[k] = c > 0xfff ? 0 : (UWORD)c; continue; }
            g[0] = g[1] = g[2] = 0;
            if (k < cm->Count) GetRGB32(cm, k, 1, g);
            for (bStock[k] = 0, c = 0, j = 0; j < 3; j++) {
                bStock[k] = bStock[k] << 4 | g[j] >> 28; c = c << 4 | (g[j] >> 24 & 0xf);
            }
            if (c != bStock[k]) bSlo[k] = PCP_LO | (UWORD)c;   /* not a 12-bit colour: a LOCT pair puts it back */
        }
    }
    for (k = 0; k < 32; k++) { stock[k] = bStock[k]; slo[k] = bSlo[k]; }
}

/* merge every slot, compare, then nothing, a poke, or a new list and one RethinkDisplay. Holds s->sem.
   fast: every slot's entries sit where the last merge saw them (pcpSet checked), so the table keeps its keys and
   pcpFill takes the values from s->src: no merge (a 68000 merges a strip picture in seconds per call) */
static WORD commit(struct UCopShare *s, WORD fast)
{
    const struct PcpEnt **src = NULL;
    struct PcpFrag f[PCP_SLOTS];
    UWORD stock[32], slo[32], bm;
    struct PcpEnt *t = NULL;
    struct UCopList *u = NULL, *was, *pre = NULL;
    LONG tn, max = 0;
    WORD k, nf = 0, d, aga, m0, m1, lace;
    struct View *av;
    if (!fast) dropSrc(s);   /* the slots moved: the sources point at old places until the merge sets them anew */
    if (!s->vp) return PCP_FAIL;   /* dropped: the screen is gone */
    if (!ours(s)) return PCP_YIELD;   /* before the merge: a retry every look stays cheap */
    for (k = 0; k < PCP_SLOTS; k++)
        if (s->slot[k].owner && s->slot[k].n) { f[nf].e = s->slot[k].e; f[nf].n = s->slot[k].n; f[nf].cls = s->slot[k].cls; max += 2 * f[nf].n; nf++; }
    base(s->vp->ColorMap, stock, slo);
    aga = GfxBase->LibNode.lib_Version >= 39 && (GfxBase->ChipRevBits0 & GFXF_AA_ALICE);
    if (fast) {
        max = s->tcap; tn = s->tn;
        if (!(t = AllocMem(max * sizeof(*t), MEMF_PUBLIC))) return PCP_NOMEM;
        d = pcpRefill(s->tab, t, s->src, tn, stock, slo, aga);   /* CopyMem + pcpFill + pcpDiff in one walk */
    } else {
        if (max && !(t = AllocMem(max * sizeof(*t), MEMF_PUBLIC))) return PCP_NOMEM;
        if (max && !(src = AllocMem(max * sizeof(*src), MEMF_PUBLIC))) { FreeMem(t, max * sizeof(*t)); return PCP_NOMEM; }
        /* shortcut: a View or ViewPort that moves with every fragment unchanged keeps the old wrap row until the next
           merge, re-merge on a screen move if a late put-back is ever seen there */
        av = GfxBase->ActiView;
        lace = (WORD)((s->vp->Modes & LACE) != 0);
        tn = pcpMerge(f, nf, stock, slo, aga, t, max, src,
                      av ? (WORD)(((255 - av->DyOffset) << lace) - s->vp->DyOffset) : PCP_NOWRAP);   /* 2 * entries is always room */
        d = pcpDiff(s->tab, s->tn, t, tn);
    }
    if (d != PCP_HEAVY && tn) {   /* a SPRES client came, went or moved: the LOCT pairs change, poke leaves them */
        pcpRange(s->slot, 0, &bm, &m0, &m1);
        if (m0 != s->m0 || m1 != s->m1 || bm != s->bm) d = PCP_HEAVY;
        k = pcpBandOf(s->slot);   /* the overlay band came, went or moved */
        if (k < 0 ? s->bn : (s->slot[k].by != s->by || s->slot[k].bn != s->bn || s->slot[k].bd != s->bd
                             || s->slot[k].bpl != s->bpl)) d = PCP_HEAVY;
    }
    if (d == PCP_SAME && s->list && !s->vp->UCopIns) d = PCP_HEAVY;   /* our list was taken and given back as NULL */
    if (d == PCP_LIGHT && !poke(s, t, tn)) d = PCP_HEAVY;
    if (d == PCP_HEAVY) {
        if (tn && !(u = build(s, t, tn))) d = PCP_NOMEM;
        else {
            Forbid();
            /* a foreign list: yield, never overwrite it. NULL (a foreign list removed, ours with it) is ours again;
               s->old stays NULL: a list found at the first install is foreign, so old is never anything else */
            if (!ours(s)) d = PCP_YIELD;
            else { pre = s->vp->UCopIns; s->vp->UCopIns = u ? u : s->old; }
            Permit();
        }
        if (d >= PCP_FAIL) {
            freeList(u);
            if (t) FreeMem(t, max * sizeof(*t));
            if (src) FreeMem(src, max * sizeof(*src));
            return d;
        }
        RethinkDisplay();
        was = s->list; s->list = u; s->count++;
        if (pre != was && kept(pre)) freeList(pre);   /* a lost list its saver put back: off the screen now */
        if (retire(was, pre)) freeList(was);   /* the last-owner rule (pcpRetire): lost, it stays, blanked */
    }
    if (d == PCP_SAME && (fast || !t)) { if (t) FreeMem(t, max * sizeof(*t)); return d; }
    if (!fast) s->src = src;   /* a merge, SAME too: its sources replace the old ones, its table the equal old one */
    if (s->tab) FreeMem(s->tab, s->tcap * sizeof(*t));
    s->tab = t; s->tn = tn; s->tcap = max;
    return d;
}

WORD pcpOpen(struct ViewPort *vp)
{
    struct UCopShare *s;
    WORD k = -1, i;
    Forbid();
    if (!(s = (struct UCopShare *)FindPort(PCP_PORT)) && (s = AllocMem(sizeof(*s), MEMF_PUBLIC | MEMF_CLEAR))) {
        for (i = 0; PCP_PORT[i]; i++) s->name[i] = PCP_PORT[i];
        s->mp.mp_Node.ln_Name = s->name;
        s->mp.mp_Node.ln_Type = NT_MSGPORT;
        s->mp.mp_Flags = PA_IGNORE;
        s->mp.mp_MsgList.lh_Head = (struct Node *)&s->mp.mp_MsgList.lh_Tail;   /* NewList is amiga.lib */
        s->mp.mp_MsgList.lh_TailPred = (struct Node *)&s->mp.mp_MsgList.lh_Head;
        s->version = PCP_VERSION;
        s->vp = vp;
        InitSemaphore(&s->sem);
        AddPort(&s->mp);
    }
    if (s && (k = pcpJoin(s->version, s->vp, vp, s->slot)) >= 0) { s->slot[k].owner = FindTask(NULL); s->slot[k].cls = PCP_CLS_BAND; s->slot[k].bn = 0; }   /* v1: -1, untouched; a reused slot starts as a band */
    Permit();
    return k;
}

WORD pcpLost(void)
{
    struct UCopShare *s = share();
    WORD r;
    if (!s) return 0;
    ObtainSemaphore(&s->sem);   /* commit sets UCopIns and list apart: never read between the two */
    r = s->vp && s->list && s->vp->UCopIns != s->list;
    ReleaseSemaphore(&s->sem);
    return r;
}

WORD pcpPicture(struct ViewPort *vp)
{
    struct UCopShare *s;
    const char *a, *b;
    WORD k, on = 0;
    Forbid();   /* slots change owner under Forbid; a task's name stays while it owns a slot */
    if ((s = (struct UCopShare *)FindPort(PCP_PORT)) && s->version == PCP_VERSION && s->vp == vp)
        for (k = 0; k < PCP_SLOTS && !on; k++)
            if (s->slot[k].owner && s->slot[k].n && (a = s->slot[k].owner->tc_Node.ln_Name)) {
                for (b = PCP_PICTURE; *a && *a == *b; a++, b++) ;
                on = *a == *b;
            }
    Permit();
    return on;
}

WORD pcpSet(WORD k, const struct PcpEnt *e, LONG n)
{
    struct UCopShare *s = share();
    struct PcpSlot *sl;
    struct PcpEnt *ne;
    WORD d, fast;
    if (!s || k < 0 || k >= PCP_SLOTS || !s->slot[k].owner || n < 0) return PCP_FAIL;
    ObtainSemaphore(&s->sem);
    sl = &s->slot[k];
    if (n > sl->cap) {   /* a fresh buffer: check and copy in one pass; a bad list frees it and leaves the slot as it was */
        if (!(ne = AllocMem(n * sizeof(*ne), MEMF_PUBLIC))) { ReleaseSemaphore(&s->sem); return PCP_NOMEM; }
        if (!vcopy(e, n, ne)) { FreeMem(ne, n * sizeof(*ne)); ReleaseSemaphore(&s->sem); return PCP_FAIL; }
        if (sl->e) FreeMem(sl->e, sl->cap * sizeof(*ne));
        sl->e = ne; sl->cap = n; fast = 0;   /* n > cap >= old n: never the same places */
    } else {
        /* only colours change: the merge would keep every place. pcpKeep 1 is pcpValid and pcpSame in one walk */
        fast = s->src && n == sl->n && (!n || e) && pcpKeep(sl->e, e, n);
        if (!fast && !pcpValid(e, n)) { ReleaseSemaphore(&s->sem); return PCP_FAIL; }
        if (n) CopyMem((APTR)e, sl->e, n * sizeof(*e));
    }
    sl->n = n;
    d = commit(s, fast);
    ReleaseSemaphore(&s->sem);
    return d;
}

/* pcpClose (dead 0) and pcpDrop (dead 1: the screen, its ViewPort and the UCopIns on it are gone) */
static void leave(WORD k, WORD dead)
{
    struct UCopShare *s = share();
    struct PcpSlot *sl;
    WORD last, j, back = 0;
    if (!s || k < 0 || k >= PCP_SLOTS || !s->slot[k].owner) return;
    ObtainSemaphore(&s->sem);
    if (dead && s->vp) {   /* CloseScreen freed our list with the ViewPort's lists: forget both, free nothing twice */
        s->vp = NULL; s->list = NULL; s->old = NULL;
        dropSrc(s);
        if (s->tab) FreeMem(s->tab, s->tcap * sizeof(*s->tab));
        s->tab = NULL; s->tn = s->tcap = 0;
    }
    sl = &s->slot[k];
    if (sl->e) FreeMem(sl->e, sl->cap * sizeof(*sl->e));
    sl->e = NULL; sl->n = sl->cap = 0;
    Forbid();
    sl->owner = NULL;
    for (last = 1, j = 0; j < PCP_SLOTS; j++) if (s->slot[j].owner) last = 0;
    if (last) {
        RemPort(&s->mp);
        if (s->vp && s->list) {
            if (s->vp->UCopIns == s->list) { s->vp->UCopIns = s->old; back = 1; }
            /* lost (W240, W242): another program's list is up and it may put ours back: blanked, never freed here */
            else if (!retire(s->list, s->vp->UCopIns)) s->list = NULL;
        }
    }
    Permit();
    if (!last) { if (s->vp) commit(s, 0); ReleaseSemaphore(&s->sem); return; }   /* the base comes back where this one was */
    ReleaseSemaphore(&s->sem);   /* no slot left, so nobody waits on it */
    if (back) RethinkDisplay();
    freeList(s->list);
    dropSrc(s);
    if (s->tab) FreeMem(s->tab, s->tcap * sizeof(*s->tab));
    FreeMem(s, sizeof(*s));
}

void pcpSpres(WORD k, UWORD spres)
{
    struct UCopShare *s = share();
    if (!s || k < 0 || k >= PCP_SLOTS || !s->slot[k].owner) return;
    ObtainSemaphore(&s->sem);
    s->slot[k].spres = spres;
    ReleaseSemaphore(&s->sem);
}

WORD pcpBand(WORD k, WORD y0, WORD y1, UWORD d, ULONG plane)
{
    struct UCopShare *s = share();
    WORD j, ok;
    if (!s || k < 0 || k >= PCP_SLOTS || !s->slot[k].owner || d < 1 || d > 7) return 0;
    ObtainSemaphore(&s->sem);
    j = pcpBandOf(s->slot);
    ok = j < 0 || j == k;   /* one band on the ViewPort: a second claim is refused */
    if (ok) { s->slot[k].by = y0; s->slot[k].bn = y1 >= y0 ? y1 - y0 + 1 : 0; s->slot[k].bd = d; s->slot[k].bpl = plane; }
    ReleaseSemaphore(&s->sem);
    return ok;
}

void pcpClass(WORD k, UWORD cls)
{
    struct UCopShare *s = share();
    if (!s || k < 0 || k >= PCP_SLOTS || !s->slot[k].owner) return;
    ObtainSemaphore(&s->sem);
    s->slot[k].cls = cls;
    dropSrc(s);   /* the winners change with the class: the next pcpSet merges, no fast path */
    ReleaseSemaphore(&s->sem);
}

void pcpClose(WORD k) { leave(k, 0); }

void pcpDrop(WORD k) { leave(k, 1); }
#endif
