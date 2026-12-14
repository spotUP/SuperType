/* rbbandtest.c -- host test for rbband.h (supertype.c rbCopper, W245 carriers-row): the text pen keeps the old
   per-line colours; each carrier register gets one held colour per text row, the old colour of the row's middle line;
   without CARRIERS the band is the old band entry for entry. old() is the per-line loop rbCopper had before. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
typedef short WORD; typedef unsigned short UWORD; typedef int LONG; typedef unsigned char UBYTE;
#define WHEEL 192
#define PCP_LO 0x8000
#define PCP_HOLD 0x2000
struct PcpEnt { WORD line; UWORD h; UWORD reg; UWORD val; UWORD lo; };
#include "../rbband.h"

static UWORD tHi[WHEEL], tLo[WHEEL];
static struct PcpEnt eo[8000], en[8000];

static LONG old(struct PcpEnt *e, WORD a, WORD b, WORD y0, WORD y1, const UBYTE *regs, WORD nr, WORD pen, WORD ps, WORD p, WORD aga)
{
    WORD y, r; LONG n = 0;
    for (y = a; y <= b; y++) {
        UWORD hi = tHi[p], lo = aga ? tLo[p] : 0;
        WORD in = y >= y0 && y <= y1;
        for (r = 0; r < nr; r++)
            if (regs[r] != pen || in || ps) {
                e[n].line = y; e[n].h = 0; e[n].reg = (UWORD)(0x180 + 2 * regs[r]); e[n].val = hi; e[n].lo = lo; n++;
            }
        if ((p += 3) >= WHEEL) p -= WHEEL;
    }
    return n;
}

/* the colour reg shows on line y, hold resolved: -1 when no entry and no hold reaches it */
static LONG eff(const struct PcpEnt *e, LONG n, UWORD reg, WORD y)
{
    LONG i, v = -1;
    for (i = 0; i < n && e[i].line <= y; i++)
        if (e[i].reg == reg) {
            if (e[i].line == y) return ((LONG)e[i].val << 16) | (e[i].lo & ~PCP_HOLD);
            v = e[i].lo & PCP_HOLD ? ((LONG)e[i].val << 16) | (e[i].lo & ~PCP_HOLD) : -1;
        }
    return v;
}

static long cases, oldN, newN;
static void check(WORD a, WORD b, WORD y0, WORD y1, WORD r0, WORD ry, WORD pen, WORD sc, WORD p, WORD aga)
{
    UBYTE regs[5]; WORD nr, r, y, ps;
    LONG no, nn, i;
    for (r = 1, nr = 0; r < 32; r++)   /* as rbCopper: by register, the pen on a sprite register once */
        if ((sc && r >= 19 && !((r - 19) & 3)) || r == pen) regs[nr++] = (UBYTE)r;
    ps = sc && pen >= 19 && !((pen - 19) & 3);
    no = old(eo, a, b, y0, y1, regs, nr, pen, ps, p, aga);
    nn = rbBand(en, a, b, y0, y1, r0, ry, regs, nr, pen, ps, sc, p, tHi, tLo, aga);
    assert(nn <= (LONG)(b - a + 1) * (sc ? 5 : 1));   /* rbCopper's rbCap bound still holds */
    for (i = 1; i < nn; i++)   /* sorted by (line, reg), no key twice: pcpValid's order */
        assert(en[i - 1].line < en[i].line || (en[i - 1].line == en[i].line && en[i - 1].reg < en[i].reg));
    if (!sc) {
        assert(nn == no);
        for (i = 0; i < nn; i++)
            assert(en[i].line == eo[i].line && en[i].reg == eo[i].reg && en[i].val == eo[i].val && en[i].lo == eo[i].lo);
    }
    for (r = 0; r < nr; r++) {
        UWORD reg = (UWORD)(0x180 + 2 * regs[r]);
        WORD rs = a, nb = r0;
        while (nb <= a) nb += ry;
        for (y = a; y <= b; y++) {
            if (y == nb) { rs = y; nb += ry; }
            if (regs[r] == pen) assert(eff(en, nn, reg, y) == eff(eo, no, reg, y));
            else {   /* the old colour of the row's middle line */
                WORD re = nb - 1 < b ? nb - 1 : b;
                assert(eff(en, nn, reg, y) == eff(eo, no, reg, (WORD)(rs + ((re - rs) >> 1))));
            }
        }
        assert(eff(en, nn, reg, (WORD)(b + 1)) == -1);   /* every hold ended by line b */
    }
    cases++; oldN += no; newN += nn;
}

int main(void)
{
    WORD i, f, aga, sc, k;
    static const WORD pens[] = { 1, 3, 19, 23, 17 };
    srand(245);
    for (i = 0; i < WHEEL; i++) { tHi[i] = (UWORD)(rand() & 0xfff); tLo[i] = (UWORD)(PCP_LO | (rand() & 0xfff)); }
    for (f = 0; f < 12; f++)   /* frames: shift 2 per frame */
        for (aga = 0; aga < 2; aga++)
            for (sc = 0; sc < 2; sc++)
                for (k = 0; k < 5; k++) {
                    WORD p = (WORD)((f * 4 + k * 7) % WHEEL), pen = pens[k];
                    check(44, 243, 60, 120, 44, 8, pen, sc, p, aga);    /* lores, rows from the window top */
                    check(30, 229, 30, 229, 37, 8, pen, sc, p, aga);    /* typed full window, row grid off a */
                    check(50, 51, 50, 51, 44, 8, pen, sc, p, aga);      /* two lines */
                    check(20, 419, 100, 99, 20, 16, pen, sc, p, aga);   /* LACE-size rows, nothing typed */
                    check(10, 200, 0, 300, 10, 1, pen, sc, p, aga);     /* 1-line rows */
                }
    printf("rbbandtest: %ld cases ok, entries old %ld new %ld (%.1f%%)\n", cases, oldN, newN, 100.0 * newN / oldN);
    return 0;
}
