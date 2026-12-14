/* rbband.h -- the rainbow band's entries (supertype.c rbCopper); pure, host-tested: tests/rbbandtest.c.
   Lines a..b get the band; the wheel position of line a is p (0..WHEEL-1), 3 more per line. The text pen (pen, in
   regs) gets its line's colour on every line of y0..y1, or on every line when ps (the pen is a carrier register).
   With carriers (sc) the other registers in regs are the sprites' colour 3: they get one colour per text row
   (W245, owner 2026-12-13: "per-row band"), a PCP_HOLD entry at the row's first line (rows start at r0 + k * ry;
   line a starts the first one) with the colour of the row's middle line, ended by a plain entry on line b. On the
   A500 the old band was 5 entries on every line of the inner window (~950), each written every update; now the pen's
   lines plus 4 per row. Without sc, regs is the pen alone and the result is the old band. tHi/tLo: the wheel's
   colours, lo used on AGA only. Returns the entry count; e needs room for (b - a + 1) + nr * (rows + 2). */
#ifndef RBBAND_H
#define RBBAND_H
static LONG rbBand(struct PcpEnt *e, WORD a, WORD b, WORD y0, WORD y1, WORD r0, WORD ry, const UBYTE *regs, WORD nr,
                   WORD pen, WORD ps, WORD sc, WORD p, const UWORD *tHi, const UWORD *tLo, WORD aga)
{
    WORD y, r, nb = r0, q, m;
    UWORD shi = 0, slo = 0, hi, lo, reg;
    LONG n = 0;
    if (ry < 1) ry = 1;
    while (nb <= a) nb += ry;   /* the first row start after a: a starts its own (partial) row */
    for (y = a; y <= b; y++) {
        WORD in = (y >= y0 && y <= y1) || ps, row = sc && (y == a || y == nb || y == b);
        hi = tHi[p]; lo = aga ? tLo[p] : 0;
        if (sc && (y == a || y == nb)) {   /* a row starts: its colour is its middle line's */
            if (y == nb) nb += ry;
            m = ((nb - 1 < b ? nb - 1 : b) - y) >> 1;
            for (q = p + 3 * m; q >= WHEEL; q -= WHEEL) ;
            shi = tHi[q]; slo = aga ? tLo[q] : 0;
        }
        for (r = 0; r < nr; r++) {
            reg = (UWORD)(0x180 + 2 * regs[r]);
            if (regs[r] == pen) {
                if (!in) continue;
                e->val = hi; e->lo = lo;
            } else if (row) {
                e->val = shi; e->lo = y == b ? slo : (UWORD)(slo | PCP_HOLD);   /* line b ends the hold it started */
            } else continue;
            e->line = y; e->h = 0; e->reg = reg; e++; n++;
        }
        if ((p += 3) >= WHEEL) p -= WHEEL;
    }
    return n;
}
#endif
