/* pcptest.c -- host test of piccopper's pure part (pcpGrab, pcpValid, pcpMerge, pcpDiff, pcpJoin, pcpKeep, pcpRefill): the merge rule
   of plan 11.8 on small fragments, v2's h ordering and AGA low nibbles, v4's PCP_REST put-back; build and run with `make pcptest` */
#include <stdio.h>
#include <string.h>
#define PCP_HOST
#define COPPER_MOVE 0   /* graphics/copper.h's CopIns, so piccopper.c's copFill is built on the host */
#define COPPER_WAIT 1
struct CopIns { short OpCode; union { struct { short u1, u2; } u4; } u3; };   /* 6 bytes, no padding, as on the Amiga */
#define VWAITPOS u3.u4.u1
#define DESTADDR u3.u4.u1
#define HWAITPOS u3.u4.u2
#define DESTDATA u3.u4.u2
#include "../piccopper.c"

/* graphics.library's CWait/CMove + CBump as two models: the register stored as its offset (aw 0) or as the low word
   of its 0xdff000 address (aw 1); copFill must equal both */
static struct CopIns cla[256], clb[256];
static void lib(struct CopIns *d, const struct PcpCop *c, int aw)
{
    memset(d, 0, sizeof(*d));
    if (c->op) { d->OpCode = COPPER_MOVE; d->DESTADDR = (short)(aw ? 0xf000 | c->a : c->a); d->DESTDATA = (short)c->v; }
    else { d->OpCode = COPPER_WAIT; d->VWAITPOS = (short)c->a; d->HWAITPOS = (short)c->v; }
}
/* build()'s two ways on table t: every instruction through the library, or entry 0 through it and copFill after */
static int fillSame(const struct PcpEnt *t, LONG tn, UWORD b, UWORD bm, WORD m0, WORD m1, int aw)
{
    struct PcpCop c[7];
    UWORD at = 0;
    LONG i, n, k, na = 0, nb = 0;
    WORD wv = 0, wh = 0;
    memset(clb, 0x55, sizeof(clb));   /* the fill must write every byte */
    for (i = 0; i < tn; i++)
        for (n = pcpIns(t, i, b, bm, m0, m1, &at, c), k = 0; k < n; k++) lib(&cla[na++], &c[k], aw);
    at = 0; n = pcpIns(t, 0, b, bm, m0, m1, &at, c);
    for (k = 0; k < n; k++) lib(&clb[nb++], &c[k], aw);
    wv = c[0].a; wh = c[0].v;
    nb += copFill(&clb[nb], &clb[0], wv, wh, &clb[1], 0x1fe, t + 1, t + tn, b, bm, m0, m1, at);
    return na == nb && na > 2 && (m0 <= m1 || pcpCount(t, tn) == na + 1) && !memcmp(cla, clb, na * sizeof(*cla));
}

static int fails;
static UWORD stock[32];
static struct PcpEnt out[64];

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "[OK]" : "[FAIL]", what);
    if (!ok) fails++;
}

/* the index of (line, h, reg) in a merged table, -1 when no entry */
static int idx(const struct PcpEnt *t, LONG n, WORD line, UWORD h, UWORD reg)
{
    LONG i;
    for (i = 0; i < n; i++) if (t[i].line == line && t[i].h == h && t[i].reg == reg) return (int)i;
    return -1;
}

/* the value of reg at h 0 of line in a merged table, -1 when no entry */
static int at(const struct PcpEnt *t, LONG n, WORD line, UWORD reg)
{
    int i = idx(t, n, line, 0, reg);
    return i < 0 ? -1 : t[i].val;
}

static int sorted(const struct PcpEnt *t, LONG n)
{
    LONG i;
    for (i = 1; i < n; i++)
        if (t[i].line < t[i - 1].line || (t[i].line == t[i - 1].line && t[i].h < t[i - 1].h)) return 0;
    return 1;
}

int main(void)
{
    /* picture: lines 10..19, pen 3 (0x186); cursor: lines 15..16, pen 3 and pen 1 (0x182) */
    struct PcpEnt pic[10], cur[] = { { 15, 0, 0x182, 0x0f0, 0 }, { 15, 0, 0x186, 0xf00, 0 }, { 16, 0, 0x186, 0xf00, 0 } };
    struct PcpEnt far[] = { { 40, 0, 0x184, 0x00f, 0 } }, bad[] = { { 5, 0, 0x186, 1, 0 }, { 4, 0, 0x186, 1, 0 } };
    /* Happy Cursor's screen pen path (G1): pen 1 rainbow from column 0x50, put back at 0x58, on lines 15 and 16 */
    struct PcpEnt hc[] = { { 15, 0x50, 0x182, 0xf0f, 0 }, { 15, 0x58, 0x182, 0x111, 0 },
                           { 16, 0x50, 0x182, 0x0ff, 0 }, { 16, 0x58, 0x182, 0x111, 0 } };
    /* a line-wide pen 1 on lines 15..17 (the picture's shape) and a 24-bit entry (G3) */
    struct PcpEnt wide[] = { { 15, 0, 0x182, 0x234, 0 }, { 16, 0, 0x182, 0x234, 0 }, { 17, 0, 0x182, 0x234, 0 } };
    struct PcpEnt deep[] = { { 30, 0, 0x188, 0xabc, PCP_LO | 0x123 } };
    struct PcpEnt hbad[] = { { 15, 0x58, 0x182, 1, 0 }, { 15, 0x50, 0x182, 1, 0 } };
    struct PcpFrag f[2] = { { 0 } };   /* cls 0: band, as a version 5 client */
    struct PcpSlot s[PCP_SLOTS];
    struct PcpEnt old[64];
    LONG n, on;
    int k, ok;
    for (k = 0; k < 32; k++) stock[k] = (UWORD)(0x111 * (k & 15));
    for (k = 0; k < 10; k++) { pic[k].line = (WORD)(10 + k); pic[k].h = 0; pic[k].reg = 0x186; pic[k].val = (UWORD)(0x100 + k); pic[k].lo = 0; }

    /* single fragment passes through, the line after it gets the stock colour */
    f[0].e = pic; f[0].n = 10;
    n = pcpMerge(f, 1, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    for (ok = n == 11, k = 0; ok && k < 10; k++) ok = at(out, n, (WORD)(10 + k), 0x186) == 0x100 + k;
    check(ok && at(out, n, 20, 0x186) == stock[3] && sorted(out, n), "single fragment passes through, base after it");

    /* two fragments on disjoint lines both present, each closed by its base */
    f[1].e = far; f[1].n = 1;
    n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(n == 13 && at(out, n, 15, 0x186) == 0x105 && at(out, n, 40, 0x184) == 0x00f && at(out, n, 41, 0x184) == stock[2]
          && at(out, n, 20, 0x186) == stock[3] && sorted(out, n), "two fragments on disjoint lines both present");

    /* overlap: the cursor (2 lines) beats the picture (10 lines) on 15 and 16, in either slot order; pen 1 has no
       other owner and goes back to stock on 16; the picture comes back on 17 */
    f[1].e = cur; f[1].n = 3;
    n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    ok = at(out, n, 15, 0x186) == 0xf00 && at(out, n, 16, 0x186) == 0xf00 && at(out, n, 14, 0x186) == 0x104
         && at(out, n, 17, 0x186) == 0x107 && at(out, n, 15, 0x182) == 0x0f0 && at(out, n, 16, 0x182) == stock[1];
    f[0].e = cur; f[0].n = 3; f[1].e = pic; f[1].n = 10;
    on = pcpMerge(f, 2, stock, NULL, 0, old, 64, NULL, PCP_NOWRAP);
    check(ok && on == n && at(old, on, 15, 0x186) == 0xf00 && sorted(out, n), "overlap: fewest lines wins");

    /* close: with the picture gone the cursor's lines are followed by the stock colour, not the picture's */
    f[0].e = cur; f[0].n = 3;
    n = pcpMerge(f, 1, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(n == 5 && at(out, n, 17, 0x186) == stock[3] && at(out, n, 16, 0x182) == stock[1] && at(out, n, 14, 0x186) < 0,
          "close restores the base colour");
    /* the last fragment closed: an empty table, a structural change (the list goes) */
    check(pcpMerge(f, 0, stock, NULL, 0, old, 64, NULL, PCP_NOWRAP) == 0 && pcpDiff(out, n, old, 0) == PCP_HEAVY, "no fragment: empty, heavy");

    /* compare before store: the same merge again is no store; a value change is light; a moved line is heavy */
    f[0].e = pic; f[0].n = 10; f[1].e = cur; f[1].n = 3;
    on = pcpMerge(f, 2, stock, NULL, 0, old, 64, NULL, PCP_NOWRAP);
    n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(pcpDiff(old, on, out, n) == PCP_SAME, "unchanged merge: no store");
    pic[2].val = 0xabc;
    n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(pcpDiff(old, on, out, n) == PCP_LIGHT, "value change only: light (poke in place)");
    cur[0].line = 14;   /* still sorted: 14/0x182, 15/0x186, 16/0x186 */
    n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(pcpDiff(old, on, out, n) == PCP_HEAVY, "line moved: heavy (new list)");

    /* room: -1 when out is too small, never past it */
    check(pcpMerge(f, 2, stock, NULL, 0, out, 4, NULL, PCP_NOWRAP) == -1, "too small an out reports -1");

    /* validation: unsorted, odd or non-colour registers refused */
    check(pcpValid(pic, 10) && pcpValid(cur, 3) && !pcpValid(bad, 2), "unsorted fragment refused");
    bad[0].reg = 0x1c0; check(!pcpValid(bad, 1), "non-colour register refused");

    /* slots: 4 clients, the 5th refused; a freed slot is taken again */
    memset(s, 0, sizeof(s));
    for (ok = 1, k = 0; k < PCP_SLOTS; k++) { WORD g = pcpGrab(s); ok = ok && g == k; if (g >= 0) s[g].owner = (struct Task *)&s[g]; }
    check(ok && pcpGrab(s) == -1, "5th client refused (4 slots)");
    s[2].owner = NULL;
    check(pcpGrab(s) == 2, "a closed slot is free again");

    /* v2 h (G1/G2): entries at (line, h) sort after h 0; the base of the line before comes at h 0 first */
    check(pcpValid(hc, 4) && !pcpValid(hbad, 2), "h: sorted by (line, h, reg), h out of order refused");
    hbad[0].h = 0xe4; check(!pcpValid(hbad, 1), "h past 0xe2 refused");
    f[0].e = hc; f[0].n = 4;
    n = pcpMerge(f, 1, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(n == 6 && sorted(out, n) && out[0].h == 0x50 && out[0].val == 0xf0f && out[1].h == 0x58 && out[1].val == 0x111
          && at(out, n, 16, 0x182) == stock[1] && idx(out, n, 16, 0, 0x182) < idx(out, n, 16, 0x50, 0x182)
          && at(out, n, 17, 0x182) == stock[1], "h: mid-line entries in order, base at h 0 before them");
    {   /* UP-Term RA-15c (rig 3): a put-back at the window's right edge on beam line 255 ran past graphics' wrap WAIT
           (255, 0xde), the copper met that WAIT on line 256 and the bottom rows lost their colours for the frame */
        struct PcpEnt wr[] = { { 100, 0xc0, 0x182, 0xf0f, 0 }, { 100, 0xd8, 0x182, 0, PCP_REST },
                               { 102, 0x40, 0x184, 0x0f0, 0 }, { 102, 0x60, 0x184, 0, PCP_REST } };
        f[0].e = wr; f[0].n = 4;
        n = pcpMerge(f, 1, stock, NULL, 1, out, 64, NULL, PCP_NOWRAP);
        check(idx(out, n, 100, 0xd8, 0x182) >= 0 && at(out, n, 101, 0x182) < 0, "wrap: off line 255 a late put-back stays");
        n = pcpMerge(f, 1, stock, NULL, 1, out, 64, NULL, 100);
        check(sorted(out, n) && idx(out, n, 100, 0xd8, 0x182) < 0 && at(out, n, 101, 0x182) == stock[1],
              "wrap: bottom rows keep their colours, a put-back past 0xdc on line 255 waits for h 0 of the next line");
        n = pcpMerge(f, 1, stock, NULL, 1, out, 64, NULL, 102);
        check(idx(out, n, 102, 0x60, 0x184) >= 0 && at(out, n, 103, 0x184) < 0, "wrap: an early put-back on line 255 stays");
        f[1].e = far; f[1].n = 1;   /* two fragments: the general merge, not one() */
        n = pcpMerge(f, 2, stock, NULL, 1, out, 64, NULL, 100);
        check(sorted(out, n) && idx(out, n, 100, 0xd8, 0x182) < 0 && at(out, n, 101, 0x182) == stock[1]
              && idx(out, n, 102, 0x60, 0x184) >= 0, "wrap: the same with another fragment on the screen");
        f[0].e = hc; f[0].n = 4;
    }
    /* merge with a line-wide fragment on the same pen: both kept, line-wide at h 0, the cursor at its column;
       the wide fragment's line 17 is not followed by a base on 17 */
    f[1].e = wide; f[1].n = 3;
    n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(sorted(out, n) && at(out, n, 15, 0x182) == 0x234 && at(out, n, 16, 0x182) == 0x234
          && out[idx(out, n, 15, 0x50, 0x182)].val == 0xf0f && out[idx(out, n, 16, 0x58, 0x182)].val == 0x111
          && at(out, n, 17, 0x182) == 0x234 && at(out, n, 18, 0x182) == stock[1] && n == 8, "h: merged with a line-wide fragment");
    /* tie at the same (line, h, reg) with equal line counts: the lower slot wins */
    f[0].e = hc; f[1].n = 4;
    { struct PcpEnt hc2[4]; memcpy(hc2, hc, sizeof(hc2)); hc2[0].val = 0x00f; f[1].e = hc2;
      n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP); ok = out[idx(out, n, 15, 0x50, 0x182)].val == 0xf0f;
      f[0].e = hc2; f[1].e = hc; n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
      check(ok && out[idx(out, n, 15, 0x50, 0x182)].val == 0x00f, "h: same (line, h, reg) tie, lower slot wins"); }
    /* moving the column is a structural change */
    f[0].e = hc; f[0].n = 4;
    on = pcpMerge(f, 1, stock, NULL, 0, old, 64, NULL, PCP_NOWRAP);
    hc[0].h = 0x52; hc[2].h = 0x52;
    n = pcpMerge(f, 1, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(pcpDiff(old, on, out, n) == PCP_HEAVY, "h: moved column is heavy");

    /* v2 lo (G3): kept on AGA, dropped (never written) off AGA; a lo value change is light, lo on/off heavy */
    f[0].e = deep; f[0].n = 1;
    on = pcpMerge(f, 1, stock, NULL, 1, old, 64, NULL, PCP_NOWRAP);
    n = pcpMerge(f, 1, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
    check(pcpValid(deep, 1) && on == 2 && old[0].lo == (PCP_LO | 0x123) && old[1].lo == 0 && n == 2 && out[0].lo == 0
          && out[0].val == 0xabc, "lo: 24-bit pair kept on AGA, dropped off AGA");
    check(pcpDiff(old, on, out, n) == PCP_HEAVY, "lo: pair on to off is heavy");
    deep[0].lo = PCP_LO | 0x456; n = pcpMerge(f, 1, stock, NULL, 1, out, 64, NULL, PCP_NOWRAP);
    check(pcpDiff(old, on, out, n) == PCP_LIGHT, "lo: low nibbles change only is light");
    deep[0].lo = 0x123; check(!pcpValid(deep, 1), "lo without PCP_LO refused");

    /* strips (STPC): one WAIT per run the copper reaches by itself; PCHG and line-only tables keep the old count */
    {   static struct PcpEnt st[3 * 6];
        struct PcpEnt pc[] = { { 10, 0, 0x180, 1, 0 }, { 10, 0, 0x182, 2, 0 }, { 11, 0, 0x180, 3, 0 }, { 11, 0, 0x182, 4, 0 } };
        LONG i, k, w = 0, old = 0;
        UWORD a = 0;
        for (i = 0; i < 4; i++) { w += pcpWait(pc, i, &a); old += 1 + (!i || pc[i].line != pc[i - 1].line); }
        check(w == 2 && pcpCount(pc, 4) == old + 2, "strips: PCHG table, WAIT per line as before");
        for (i = 0; i < 3; i++) for (k = 0; k < 6; k++) {   /* back at h 0, then 5 strips one MOVE apart from 0x40 */
            struct PcpEnt *e = &st[i * 6 + k];
            e->line = (WORD)(20 + i); e->h = k ? (UWORD)(0x40 + PCP_MOVE * (k - 1)) : 0; e->reg = k ? 0x182 : 0x180;
            e->val = (UWORD)k; e->lo = 0;
        }
        for (i = 0, w = 0, a = 0; i < 18; i++) w += pcpWait(st, i, &a);
        check(pcpValid(st, 18) && w == 6 && pcpCount(st, 18) == 18 + 6 + 2, "strips: one WAIT for the back, one per strip run");
        st[8].h += 2; for (i = 0, w = 0, a = 0; i < 18; i++) w += pcpWait(st, i, &a);
        check(w == 8, "strips: a gap in the run takes a new WAIT, the next strip too");
        deep[0].lo = PCP_LO | 0x123; a = 0; pcpWait(deep, 0, &a);
        check(a == deep[0].h + PCP_MOVE * 5, "strips: a lo entry advances 4 MOVEs (plus the mark)");
    }

    /* v3 SPRES: no client = build's old instructions word for word (PCHG, STPC, AGA lo); a client's lines get its
       SPRES in every LOCT pair, the first entry after them puts the screen's BPLCON3 back */
    {   static struct PcpEnt st[18], ag[5];
        static struct PcpCop c[7];
        static struct PcpSlot sl[PCP_SLOTS];
        struct PcpEnt pc[] = { { 10, 0, 0x180, 1, 0 }, { 10, 0, 0x182, 2, 0 }, { 11, 0, 0x180, 3, 0 }, { 11, 0, 0x182, 4, 0 } };
        const UWORD b = 0x0c20, bm = 0x0ca0;
        const struct PcpEnt *tb[3];
        LONG nt[3], i, k, m, o, same = 1;
        UWORD a, a2, w;
        WORD m0, m1;
        for (i = 0; i < 18; i++) {
            st[i].line = (WORD)(20 + i / 6); k = i % 6; st[i].h = k ? (UWORD)(0x40 + PCP_MOVE * (k - 1)) : 0;
            st[i].reg = k ? 0x182 : 0x180; st[i].val = (UWORD)k; st[i].lo = 0;
        }
        for (i = 0; i < 5; i++) { ag[i].line = (WORD)(19 + i); ag[i].h = 0; ag[i].reg = 0x182; ag[i].val = (UWORD)(0x111 * i); ag[i].lo = PCP_LO | 0x0f0; }
        tb[0] = pc; nt[0] = 4; tb[1] = st; nt[1] = 18; tb[2] = ag; nt[2] = 5;
        check(!pcpRange(sl, b, &w, &m0, &m1) && w == b && m0 > m1, "SPRES: no client, no range");
#define WANT(O, A, V) do { if (o >= m || c[o].op != (O) || c[o].a != (A) || c[o].v != (V)) same = 0; o++; } while (0)
        for (k = 0; k < 3; k++)   /* the build loop as it was before v3, against pcpIns with no range */
            for (i = 0, a = a2 = 0; i < nt[k]; i++) {
                const struct PcpEnt *t = tb[k];
                m = pcpIns(t, i, b, b, 1, 0, &a2, c); o = 0;
                if (pcpWait(t, i, &a)) WANT(0, t[i].line, t[i].h);
                if (!i) WANT(1, 0x1fe, PCP_MARK);
                WANT(1, t[i].reg, t[i].val);
                if (t[i].lo) { WANT(1, 0x106, b | 0x200); WANT(1, t[i].reg, t[i].lo & 0xfff); WANT(1, 0x106, b); }
                if (o != m) same = 0;
            }
#undef WANT
        check(same, "SPRES: no client, PCHG, STPC and AGA lo instructions as before");
        sl[1].owner = (struct Task *)sl; sl[1].spres = PCP_SPRES | 0x80; sl[1].e = &ag[1]; sl[1].n = 2;   /* lines 20, 21 */
        check(pcpRange(sl, b, &w, &m0, &m1) && w == bm && m0 == 20 && m1 == 21, "SPRES: client range and bits");
        for (i = 0, a = 0, same = 1; i < 5; i++) {
            m = pcpIns(ag, i, b, w, m0, m1, &a, c);
            k = i == 0 || i == 3 ? 2 : 1;   /* the colour MOVE: after the WAIT and the mark (entry 0) or the restore (3) */
            if (i == 3 && (c[1].a != 0x106 || c[1].v != b)) same = 0;
            if (m != k + 4 || c[k].a != 0x182 || c[k + 1].v != ((i == 1 || i == 2 ? bm : b) | 0x200)
                || c[k + 3].v != (i == 1 || i == 2 ? bm : b)) same = 0;
        }
        check(same, "SPRES: client lines get its SPRES in the LOCT pairs, the screen's back after them");
        check(pcpCount(ag, 5) == 1 + 6 + 4 * 5, "SPRES: pcpCount is the no-client count");
        for (k = 0, same = 1; k < 2; k++)
            same &= fillSame(pc, 4, b, b, 1, 0, k) && fillSame(st, 18, b, b, 1, 0, k) && fillSame(ag, 5, b, b, 1, 0, k)
                    && fillSame(ag, 5, b, w, m0, m1, k);
        check(same, "build: copFill from the library's first WAIT and MOVE equals a CWait/CMove per instruction");
        {   /* same-line h after an AGA lo entry: the copper is 4 MOVEs on (entry 2 needs no WAIT, entry 3 does) */
            struct PcpEnt lw[] = { { 40, 0, 0x180, 0x111, 0 }, { 40, 0x40, 0x182, 0x222, PCP_LO | 0x0f0 },
                                   { 40, 0x40 + 4 * PCP_MOVE, 0x184, 0x333, PCP_LO | 0x00f },
                                   { 40, 0x40 + 6 * PCP_MOVE, 0x186, 0x444, 0 }, { 40, 0x40 + 9 * PCP_MOVE, 0x188, 0x555, 0 } };
            for (k = 0, same = 1; k < 2; k++) same &= fillSame(lw, 5, b, b, 1, 0, k);
            check(same && pcpCount(lw, 5) == 1 + 3 + 5 + 4 + 2 + 2,   /* end; WAIT MARK MOVE; WAIT+4; 4; WAIT+1 twice */
                  "build: an AGA lo entry moves the copper 4 MOVEs for the next same-line WAIT (fill and count)");
        }
    }

    /* v3 24-bit base: the stock low nibbles go back with the base on AGA; NULL (12-bit stock) or off AGA no lo */
    {   static UWORD slo[32];
        struct PcpEnt one[] = { { 30, 0, 0x184, 0x123, PCP_LO | 0x456 } };
        f[0].e = one; f[0].n = 1; slo[2] = PCP_LO | 0x0a0;
        n = pcpMerge(f, 1, stock, slo, 1, out, 64, NULL, PCP_NOWRAP);
        check(n == 2 && out[1].line == 31 && out[1].val == stock[2] && out[1].lo == (PCP_LO | 0x0a0), "24-bit base: low nibbles back on AGA");
        n = pcpMerge(f, 1, stock, slo, 0, out, 64, NULL, PCP_NOWRAP);
        check(n == 2 && out[1].lo == 0, "24-bit base: off AGA no lo");
        n = pcpMerge(f, 1, stock, NULL, 1, out, 64, NULL, PCP_NOWRAP);
        check(n == 2 && out[1].lo == 0, "24-bit base: 12-bit stock as before");
    }

    /* v4 G6: Happy Cursor's screen-pen put-back (PCP_REST) on a pen Super Type's rainbow colours line-wide gives the
       rainbow's colour back right of the cursor, not stock; alone it is the base (24-bit on AGA) */
    {   static UWORD slo[32];
        struct PcpEnt st[] = { { 15, 0, 0x182, 0x234, PCP_LO | 0x567 }, { 16, 0, 0x182, 0x345, 0 }, { 17, 0, 0x182, 0x456, 0 } };
        struct PcpEnt rest[] = { { 15, 0x50, 0x182, 0xf0f, 0 }, { 15, 0x58, 0x182, 0, PCP_REST },
                                 { 16, 0x50, 0x182, 0x0ff, 0 }, { 16, 0x58, 0x182, 0, PCP_REST } };
        LONG j;
        f[0].e = st; f[0].n = 3; f[1].e = rest; f[1].n = 4;
        n = pcpMerge(f, 2, stock, NULL, 1, out, 64, NULL, PCP_NOWRAP);
        k = idx(out, n, 15, 0x58, 0x182); ok = idx(out, n, 16, 0x58, 0x182);
        check(pcpValid(rest, 4) && k >= 0 && out[k].val == 0x234 && out[k].lo == (PCP_LO | 0x567) && ok >= 0
              && out[ok].val == 0x345 && out[ok].lo == 0, "G6: put-back right of the cursor is the line's merged colour, not stock");
        check(out[idx(out, n, 15, 0x50, 0x182)].val == 0xf0f && at(out, n, 17, 0x182) == 0x456 && at(out, n, 18, 0x182) == stock[1]
              && sorted(out, n), "G6: cursor colour kept, the other lines and the base after them as before");
        for (ok = 1, j = 0; j < n; j++) if (out[j].lo == PCP_REST) ok = 0;
        check(ok, "G6: PCP_REST never reaches the merged table");
        n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
        k = idx(out, n, 15, 0x58, 0x182);
        check(k >= 0 && out[k].val == 0x234 && out[k].lo == 0, "G6: off AGA the merged colour without lo");
        f[0] = f[1]; slo[1] = PCP_LO | 0x0b0;
        n = pcpMerge(f, 1, stock, slo, 1, out, 64, NULL, PCP_NOWRAP);
        k = idx(out, n, 15, 0x58, 0x182);
        check(k >= 0 && out[k].val == stock[1] && out[k].lo == (PCP_LO | 0x0b0), "G6: put-back alone is the base, 24-bit on AGA");
        rest[1].h = 0; check(!pcpValid(&rest[1], 1), "G6: PCP_REST at h 0 refused");
        rest[1].h = 0x58; rest[1].lo = PCP_REST | 1; check(!pcpValid(rest, 4), "G6: PCP_REST with other bits refused");
    }

    /* a put-back run (the picture's right edge, h 0x8a) whose MOVEs would cover the rainbow band's WAITs at 0x92 and
       0x9a goes after the band's last entry; a band right of the run's reach leaves it where it is */
    {   struct PcpEnt pic[] = { { 82, 0x40, 0x182, 0x111, 0 }, { 82, 0x40, 0x184, 0x222, 0 }, { 82, 0x40, 0x186, 0x333, 0 },
                                { 82, 0x8a, 0x182, 0, PCP_REST }, { 82, 0x8a, 0x184, 0, PCP_REST }, { 82, 0x8a, 0x186, 0, PCP_REST } };
        struct PcpEnt band[] = { { 82, 0x92, 0x18e, 0xf00, 0 }, { 82, 0x9a, 0x18e, 0, PCP_REST } };
        f[0].e = band; f[0].n = 2; f[1].e = pic; f[1].n = 6;
        n = pcpMerge(f, 2, stock, NULL, 1, out, 64, NULL, PCP_NOWRAP);
        k = idx(out, n, 82, 0x9a, 0x182);
        check(k > idx(out, n, 82, 0x9a, 0x18e) && idx(out, n, 82, 0x8a, 0x182) < 0 && out[k].val == stock[1]
              && idx(out, n, 82, 0x92, 0x18e) >= 0 && sorted(out, n), "put-back run moved after the band's last entry");
        band[0].h = 0xd0; band[1].h = 0xd8;
        n = pcpMerge(f, 2, stock, NULL, 1, out, 64, NULL, PCP_NOWRAP);
        check(idx(out, n, 82, 0x8a, 0x182) >= 0 && idx(out, n, 82, 0xd8, 0x182) < 0, "band past the run's reach: put-back stays");
    }

    /* OCS own pen (A500 Happy Cursor own mode, KS 1.3 standin): a cursor's line-wide pen 3 (h 0, 2 lines) beats the
       picture's pen run at the window's column (h 0x40, put back at 0x8a, 3 lines) on the same register, as at h 0 */
    {   struct PcpEnt pic[] = { { 100, 0x40, 0x182, 0x111, 0 }, { 100, 0x40, 0x186, 0x333, 0 },
                                { 100, 0x8a, 0x182, 0, PCP_REST }, { 100, 0x8a, 0x186, 0, PCP_REST },
                                { 101, 0x40, 0x186, 0x334, 0 }, { 101, 0x8a, 0x186, 0, PCP_REST },
                                { 102, 0x40, 0x186, 0x335, 0 }, { 102, 0x8a, 0x186, 0, PCP_REST } };
        struct PcpEnt cur[] = { { 100, 0, 0x186, 0xf00, 0 }, { 101, 0, 0x186, 0x0f0, 0 } };
        int j, last;
        f[0].e = pic; f[0].n = 8; f[1].e = cur; f[1].n = 2;
        n = pcpMerge(f, 2, stock, NULL, 0, out, 64, NULL, PCP_NOWRAP);
        for (ok = 1, j = 100; j <= 101; j++) {   /* the colour pen 3 has from h 0x40 to the right edge: the last write at h <= 0x40 */
            for (last = -1, k = 0; k < n; k++) if (out[k].line == j && out[k].reg == 0x186 && out[k].h <= 0x40) last = out[k].val;
            if (last != (j == 100 ? 0xf00 : 0x0f0)) ok = 0;
        }
        check(ok && out[idx(out, n, 100, 0x40, 0x182)].val == 0x111 && idx(out, n, 102, 0x40, 0x186) >= 0 && sorted(out, n),
              "OCS: cursor's line-wide pen kept inside the picture's columns, the picture's other pens and lines kept");
    }

    /* pcpSet's fast path: colours change, places do not. pcpFill on the old table and sources equals a new merge,
       on AGA with lo and a non-12-bit base; the picture's pen 3 at h 0x40 on line 100 (dropped: the cursor's h 0
       pen 3 beats it) and the picture's line 15 pen 3 (dropped: fewest lines) stay dropped, the put-backs that
       took the cursor's h 0 colour take its new one */
    {   struct PcpEnt pic[] = { { 15, 0, 0x186, 0x101, 0 }, { 16, 0, 0x186, 0x102, 0 }, { 17, 0, 0x186, 0x103, 0 },
                                { 100, 0x40, 0x182, 0x111, PCP_LO | 0x111 }, { 100, 0x40, 0x186, 0x333, 0 },
                                { 100, 0x8a, 0x182, 0, PCP_REST }, { 100, 0x8a, 0x186, 0, PCP_REST },
                                { 101, 0x40, 0x186, 0x334, 0 }, { 101, 0x8a, 0x186, 0, PCP_REST } };
        struct PcpEnt cur[] = { { 15, 0, 0x186, 0xf00, 0 }, { 100, 0, 0x186, 0xf00, 0 }, { 101, 0, 0x186, 0x0f0, 0 },
                                { 101, 0x92, 0x18e, 0xf0f, PCP_LO | 0x0a0 }, { 101, 0x9a, 0x18e, 0, PCP_REST } };
        const struct PcpEnt *src[64];
        struct PcpEnt fill[64];
        UWORD slo[32];
        int j;
        memset(slo, 0, sizeof(slo)); slo[7] = PCP_LO | 0x0c0;
        f[0].e = pic; f[0].n = 9; f[1].e = cur; f[1].n = 5;
        on = pcpMerge(f, 2, stock, slo, 1, old, 64, src, PCP_NOWRAP);
        check(on > 0 && idx(old, on, 100, 0x40, 0x186) < 0 && at(old, on, 15, 0x186) == 0xf00, "fast: merge drops the beaten entries");
        for (k = 0; k < 9; k++) pic[k].val ^= 0x0ff;
        for (k = 0; k < 5; k++) { cur[k].val ^= 0xf0f; if (cur[k].lo & PCP_LO) cur[k].lo ^= 0x00f; }
        stock[7] ^= 0x00f;
        memcpy(fill, old, on * sizeof(*fill));
        pcpFill(fill, src, on, stock, slo, 1);
        n = pcpMerge(f, 2, stock, slo, 1, out, 64, NULL, PCP_NOWRAP);
        check(n == on && !memcmp(fill, out, n * sizeof(*out)) && pcpDiff(old, on, fill, on) == PCP_LIGHT,
              "fast: colour-only update equals a full merge");
        for (ok = 1, j = 0; j < n; j++) if (fill[j].val == (0x333 ^ 0x0ff) || fill[j].val == (0x101 ^ 0x0ff)) ok = 0;
        check(ok && idx(fill, n, 100, 0x40, 0x186) < 0 && at(fill, n, 15, 0x186) == (0xf00 ^ 0xf0f)
              && fill[idx(fill, n, 100, 0x8a, 0x186)].val == (0xf00 ^ 0xf0f), "fast: dropped entries stay dropped, put-back follows the cursor");
        memcpy(fill, pic, sizeof(pic)); fill[0].val = 1; fill[3].lo = 0;
        ok = pcpSame(pic, fill, 9);
        fill[5].lo = 0; ok = ok && !pcpSame(pic, fill, 9);
        fill[5].lo = PCP_REST; fill[8].h++; ok = ok && !pcpSame(pic, fill, 9);
        check(ok, "fast: pcpSame takes colours and lo, refuses a moved entry or a lost put-back");
        stock[7] ^= 0x00f;
    }
    /* W210: pcpSet's one-walk fast path equals the old passes: pcpKeep(a, e) == pcpValid(e) && pcpSame(a, e), and
       pcpRefill(a, t) leaves the table and result of CopyMem + pcpFill + pcpDiff, on AGA and not, with and without slo */
    {   struct PcpEnt pic[] = { { 15, 0, 0x186, 0x101, 0 }, { 16, 0, 0x186, 0x102, 0 }, { 17, 0, 0x186, 0x103, 0 },
                                { 100, 0x40, 0x182, 0x111, PCP_LO | 0x111 }, { 100, 0x40, 0x186, 0x333, 0 },
                                { 100, 0x8a, 0x182, 0, PCP_REST }, { 100, 0x8a, 0x186, 0, PCP_REST },
                                { 101, 0x40, 0x186, 0x334, 0 }, { 101, 0x8a, 0x186, 0, PCP_REST } };
        struct PcpEnt cur[] = { { 15, 0, 0x186, 0xf00, 0 }, { 100, 0, 0x186, 0xf00, 0 }, { 101, 0, 0x186, 0x0f0, 0 },
                                { 101, 0x92, 0x18e, 0xf0f, PCP_LO | 0x0a0 }, { 101, 0x9a, 0x18e, 0, PCP_REST } };
        const struct PcpEnt *src[64];
        struct PcpEnt e[9], want[64], got[64];
        UWORD slo[32];
        WORD dw, dg;
        int j, aga, sl, round, bad = 0, keepbad = 0, heavy = 0, light = 0, same = 0;
        memset(slo, 0, sizeof(slo)); slo[7] = PCP_LO | 0x0c0;
        f[0].e = pic; f[0].n = 9; f[1].e = cur; f[1].n = 5;
        for (aga = 0; aga < 2; aga++) for (sl = 0; sl < 2; sl++) {
            on = pcpMerge(f, 2, stock, sl ? slo : NULL, aga, old, 64, src, PCP_NOWRAP);
            for (round = 0; round < 6; round++) {
                if (round == 1) for (k = 0; k < 9; k++) pic[k].val ^= 0x0ff;            /* values only: LIGHT */
                if (round == 2) stock[7] ^= 0x00f;                                     /* a base colour moves */
                if (round == 3) cur[3].lo = 0;                                          /* lo PCP_LO to 0: HEAVY on AGA */
                if (round == 4) { cur[3].lo = PCP_LO | 0x0a0; pic[3].lo = PCP_LO; }      /* back, and lo 0 bits under PCP_LO */
                if (round == 5) slo[7] ^= 0x00f;                                       /* a base low nibble moves */
                memcpy(want, old, on * sizeof(*want));
                pcpFill(want, src, on, stock, sl ? slo : NULL, aga);
                dw = pcpDiff(old, on, want, on);
                memset(got, 0x5a, sizeof(got));
                dg = pcpRefill(old, got, src, on, stock, sl ? slo : NULL, aga);
                if (dg != dw || memcmp(got, want, on * sizeof(*got))) bad++;
                heavy += dw == PCP_HEAVY; light += dw == PCP_LIGHT; same += dw == PCP_SAME;
            }
            for (k = 0; k < 9; k++) pic[k].val ^= 0x0ff;
            stock[7] ^= 0x00f; slo[7] ^= 0x00f; pic[3].lo = PCP_LO | 0x111;
        }
        check(!bad && heavy && light && same, "fast: pcpRefill gives CopyMem + pcpFill + pcpDiff's table and result");
        for (round = 0; round < 10; round++) {
            memcpy(e, pic, sizeof(pic));
            for (j = 0; j < 9; j++) e[j].val ^= 0x5a5;
            if (round == 1) e[3].lo = 0;                    /* lo PCP_LO to 0: still the same places */
            if (round == 2) e[0].lo = PCP_LO | 0xfff;
            if (round == 3) e[5].lo = 0;                    /* a put-back lost */
            if (round == 4) e[4].lo = PCP_REST;             /* a put-back gained */
            if (round == 5) e[8].h++;                       /* moved */
            if (round == 6) e[2].line++;
            if (round == 7) e[1].reg += 2;
            if (round == 8) e[3].lo = 0x0111;               /* bad lo: pcpValid refuses */
            if (round == 9) e[0].lo = PCP_REST;             /* REST at h 0: pcpValid refuses */
            if (pcpKeep(pic, e, 9) != (pcpValid(e, 9) && pcpSame(pic, e, 9))) keepbad++;
            if ((round == 0 || round == 1 || round == 2) != pcpKeep(pic, e, 9)) keepbad++;
        }
        check(!keepbad && pcpKeep(pic, pic, 0), "fast: pcpKeep is pcpValid and pcpSame in one walk");
    }

    /* v6 priority classes: picture > console row > band, then fewest lines */
    {
        static struct PcpEnt pc[512], big[2048];
        struct PcpEnt con[] = { { 100, 0, 0x186, 0x0f0, 0 } };
        struct PcpEnt bnd[] = { { 100, 0x50, 0x186, 0xf0f, 0 }, { 100, 0x60, 0x186, 0, PCP_REST } };
        struct PcpEnt bc[] = { { 100, 0, 0x182, 0xf0f, 0 }, { 101, 0, 0x182, 0xf0f, 0 } }, cc[10], wb[21], wc[] = { { 200, 0, 0x1be, 0x123, 0 } };
        struct PcpFrag g[3] = { { 0 } };
        int i40;
        for (k = 0; k < 256; k++) {   /* a 256-line picture: pen 3 from h 0x40, put back at its right edge h 0x80 */
            pc[2 * k].line = pc[2 * k + 1].line = (WORD)k; pc[2 * k].h = 0x40; pc[2 * k + 1].h = 0x80;
            pc[2 * k].reg = pc[2 * k + 1].reg = 0x186; pc[2 * k].val = 0x500; pc[2 * k + 1].val = 0; pc[2 * k].lo = 0; pc[2 * k + 1].lo = PCP_REST;
        }
        g[0].e = con; g[0].n = 1; g[0].cls = PCP_CLS_CONSOLE; g[1].e = pc; g[1].n = 512; g[1].cls = PCP_CLS_PICTURE;
        n = pcpMerge(g, 2, stock, NULL, 0, big, 2048, NULL, PCP_NOWRAP);
        i40 = idx(big, n, 100, 0x40, 0x186);
        check(n > 0 && sorted(big, n) && at(big, n, 100, 0x186) == 0x0f0 && i40 >= 0 && big[i40].val == 0x500
              && big[idx(big, n, 100, 0x80, 0x186)].val == 0x0f0 && big[idx(big, n, 50, 0x80, 0x186)].val == stock[3],
              "v6: picture wins inside its span over a 1-row console colour, console colour back at its right edge");
        g[0].e = pc; g[0].n = 512; g[0].cls = PCP_CLS_PICTURE; g[1].e = con; g[1].n = 1; g[1].cls = PCP_CLS_CONSOLE;
        g[2].e = bnd; g[2].n = 2; g[2].cls = PCP_CLS_BAND;
        n = pcpMerge(g, 3, stock, NULL, 0, big, 2048, NULL, PCP_NOWRAP);
        i40 = idx(big, n, 100, 0x40, 0x186);
        check(n > 0 && i40 >= 0 && big[i40].val == 0x500 && idx(big, n, 100, 0x50, 0x186) < 0 && idx(big, n, 100, 0x60, 0x186) < 0
              && big[idx(big, n, 100, 0x80, 0x186)].val == 0x0f0, "v6: class decides, not slot order; a band inside the picture's span is dropped");
        g[0].cls = g[1].cls = g[2].cls = 0;
        n = pcpMerge(g, 2, stock, NULL, 0, big, 2048, NULL, PCP_NOWRAP);
        check(n > 0 && at(big, n, 100, 0x186) == 0x0f0 && idx(big, n, 100, 0x40, 0x186) < 0,
              "v6: zeroed cls is band: fewest lines wins as in version 5 (the console row beats the picture)");
        for (k = 0; k < 10; k++) { cc[k].line = (WORD)(100 + k); cc[k].h = 0; cc[k].reg = 0x182; cc[k].val = 0x00f; cc[k].lo = 0; }
        g[0].e = bc; g[0].n = 2; g[0].cls = PCP_CLS_BAND; g[1].e = cc; g[1].n = 10; g[1].cls = PCP_CLS_CONSOLE;
        n = pcpMerge(g, 2, stock, NULL, 0, big, 2048, NULL, PCP_NOWRAP);
        check(at(big, n, 100, 0x182) == 0x00f && at(big, n, 101, 0x182) == 0x00f, "v6: band vs console row: the console wins though the band has fewer lines");
        for (k = 0; k < 21; k++) { wb[k].line = 200; wb[k].h = 0; wb[k].reg = (UWORD)(0x180 + 2 * k); wb[k].val = 0xfff; wb[k].lo = 0; }
        g[0].e = wb; g[0].n = 21; g[1].e = wc; g[1].n = 1;
        n = pcpMerge(g, 2, stock, NULL, 1, big, 2048, NULL, PCP_NOWRAP);   /* AGA: 22 entries * 4 MOVEs > PCP_LINEMOVES */
        ok = at(big, n, 200, 0x1be) == 0x123;
        for (k = 0; k < 21; k++) if (at(big, n, 200, (UWORD)(0x180 + 2 * k)) >= 0) ok = 0;
        n = pcpMerge(g, 2, stock, NULL, 0, big, 2048, NULL, PCP_NOWRAP);   /* OCS: 22 MOVEs fit */
        ok = ok && at(big, n, 200, 0x180) == 0xfff && at(big, n, 200, 0x1be) == 0x123;
        n = pcpMerge(g, 1, stock, NULL, 1, big, 2048, NULL, PCP_NOWRAP);   /* the band alone keeps its line */
        check(ok && at(big, n, 200, 0x180) == 0xfff, "v6: over the line's MOVE budget the band entries go first, the console row stays");
        {   /* W226: console pens on a picture line (AGA, 17 entries * 4 MOVEs): the console skips that line only */
            struct PcpEnt pp[13], cp[8];
            for (k = 0; k < 13; k++) { pp[k].line = 200; pp[k].h = (UWORD)(0x40 + 4 * k); pp[k].reg = 0x186; pp[k].val = 0x500; pp[k].lo = 0; }
            for (k = 0; k < 8; k++) { cp[k].line = (WORD)(200 + k / 4); cp[k].h = 0x20; cp[k].reg = (UWORD)(0x198 + 2 * (k & 3)); cp[k].val = 0x345; cp[k].lo = 0; }
            g[0].e = cp; g[0].n = 8; g[0].cls = PCP_CLS_CONSOLE; g[1].e = pp; g[1].n = 13; g[1].cls = PCP_CLS_PICTURE;
            n = pcpMerge(g, 2, stock, NULL, 1, big, 2048, NULL, PCP_NOWRAP);
            check(n > 0 && sorted(big, n) && idx(big, n, 200, 0x20, 0x198) < 0 && idx(big, n, 200, 0x20, 0x19e) < 0
                  && idx(big, n, 200, 0x40, 0x186) >= 0 && idx(big, n, 201, 0x20, 0x198) >= 0,
                  "W226: over the line's MOVE budget the console pens leave the picture's line, the picture stays");
        }
    }

    /* one fragment (the picture alone) takes pcpMerge's single-fragment path: its table and src must equal the general
       merge of the same fragment beside an empty one, on a big table with gaps, h 0 and h > 0 groups and REST put-backs */
    {
        static struct PcpEnt pe[4096], o1[8192], o2[8192];
        static const struct PcpEnt *s1[8192], *s2[8192];
        static UWORD slo[32];
        struct PcpFrag g[2] = { { 0 } };
        LONG n1, n2, n = 0, i;
        int ok = 1, a, k;
        WORD ln;
        for (k = 0; k < 32; k++) slo[k] = (UWORD)(k * 3 & 0xfff);
        for (ln = 0; ln < 256; ln++) {
            if (ln % 7 == 3) continue;   /* gaps */
            for (k = 0; k < 4; k++) {
                if ((ln + k) % 3) { pe[n].line = ln; pe[n].h = 0; pe[n].reg = (UWORD)(0x180 + 2 * k); pe[n].val = (UWORD)(ln * 17 + k); pe[n].lo = (UWORD)(ln & 1 ? PCP_LO | 0x123 : 0); n++; }
            }
            for (k = 0; k < 3; k++) { pe[n].line = ln; pe[n].h = (UWORD)(0x40 + 0x10 * k); pe[n].reg = (UWORD)(0x182 + 2 * k); pe[n].val = (UWORD)(ln + k); pe[n].lo = 0; n++; }
            for (k = 0; k < 3; k++) { pe[n].line = ln; pe[n].h = 0xa0; pe[n].reg = (UWORD)(0x182 + 2 * k); pe[n].val = 0; pe[n].lo = PCP_REST; n++; }
        }
        check(pcpValid(pe, n), "single fragment: the big test fragment is valid");
        g[0].e = pe; g[0].n = n; g[0].cls = 2;
        for (a = 0; a < 2; a++) {
            n1 = pcpMerge(g, 1, stock, slo, (WORD)a, o1, 8192, s1, PCP_NOWRAP);
            n2 = pcpMerge(g, 2, stock, slo, (WORD)a, o2, 8192, s2, PCP_NOWRAP);
            ok = ok && n1 > n && n1 == n2 && !memcmp(o1, o2, (size_t)n1 * sizeof(*o1));
            for (i = 0; ok && i < n1; i++) ok = s1[i] == s2[i];
        }
        check(ok, "single fragment: the fast path's table and src equal the general merge (OCS and AGA)");
    }

    /* vtcon's console rows (one fragment, AGA 24-bit base): a row colour at h 0x40 put back to the base at 0xda
       leaves the register at the base, so the next line gets no h 0 base restore (it cost 4 MOVEs per pen and the
       line overran under hires DMA); a put-back that wrote the line's h 0 colour still gets its base next line */
    {   static UWORD slo[32];
        struct PcpEnt row[] = { { 42, 0x40, 0x188, 0xc00, 0 }, { 42, 0x40, 0x18a, 0xeee, 0 },
                                { 42, 0xda, 0x188, 0, PCP_REST }, { 42, 0xda, 0x18a, 0, PCP_REST },
                                { 43, 0x40, 0x188, 0x0c0, 0 }, { 43, 0x40, 0x18a, 0x000, 0 },
                                { 43, 0xda, 0x188, 0, PCP_REST }, { 43, 0xda, 0x18a, 0, PCP_REST },
                                { 50, 0, 0x186, 0x123, 0 }, { 50, 0x40, 0x186, 0x456, 0 }, { 50, 0xda, 0x186, 0, PCP_REST } };
        struct PcpFrag g[2] = { { 0 } };
        int a, nn;
        slo[4] = PCP_LO | 0xe24; slo[5] = PCP_LO | 0x188;
        g[0].e = row; g[0].n = 11; g[0].cls = 1;
        for (nn = 1; nn <= 2; nn++)
            for (a = 0; a < 2; a++) {
                n = pcpMerge(g, (WORD)nn, stock, slo, (WORD)a, out, 64, NULL, PCP_NOWRAP);
                check(n == 12 && idx(out, n, 43, 0, 0x188) < 0 && idx(out, n, 43, 0, 0x18a) < 0 && idx(out, n, 44, 0, 0x188) < 0
                      && idx(out, n, 44, 0, 0x18a) < 0 && out[idx(out, n, 43, 0xda, 0x188)].val == stock[4] && sorted(out, n),
                      nn == 1 ? "REST to base: no base restore on the next line (single fragment)"
                              : "REST to base: no base restore on the next line (general merge)");
                k = idx(out, n, 51, 0, 0x186);
                check(out[idx(out, n, 50, 0xda, 0x186)].val == 0x123 && k >= 0 && out[k].val == stock[3],
                      "REST to the line's h 0 colour: the base still follows on the next line");
            }
    }

    /* v2 G5: a NULL UCopIns is reclaimable, a foreign list is not */
    check(pcpOurs((void *)0, &s[0]) && pcpOurs(&s[0], &s[0]) && pcpOurs((void *)0, (void *)0) && !pcpOurs(&s[1], &s[0])
          && !pcpOurs(&s[1], (void *)0), "NULL UCopIns reclaimed, foreign list yields");
    {   /* W233: a dead registry's list left on UCopIns is taken over, another program's list still yields */
        static const struct PcpCop w = { 0, 26, 64 }, mk = { 1, 0x1fe, PCP_MARK }, mv = { 1, 0x198, 0x345 };
        struct CopIns o[3], f[3];
        lib(&o[0], &w, 0); lib(&o[1], &mk, 1); lib(&o[2], &mv, 1);
        lib(&f[0], &w, 0); lib(&f[1], &mv, 1); lib(&f[2], &mk, 1);
        check(pcpMarked(o, 3) && !pcpMarked(f, 3) && !pcpMarked(o, 1) && !pcpMarked((void *)0, 0),
              "picture colour comes back after a registry died with its list on the screen");
    }

    {   /* v7 hold: no base on the next line; a higher class gives the held colour back, not stock */
        static struct PcpEnt con[] = { { 10, 0, 0x182, 0x111, PCP_HOLD }, { 10, 0, 0x184, 0x222, PCP_HOLD | PCP_LO | 0x345 },
                                       { 40, 0, 0x182, 0x333, 0 } };
        static const struct PcpEnt top[] = { { 20, 0, 0x182, 0x999, 0 }, { 21, 0x40, 0x182, 0x888, 0 }, { 21, 0x60, 0x182, 0, PCP_REST } };
        static const struct PcpEnt hr[] = { { 10, 0, 0x182, 0x111, PCP_HOLD | PCP_REST } };
        static struct PcpEnt big[61], bo[160], plain[3];
        const struct PcpEnt *sr[64];
        struct PcpFrag hf[2];
        LONG n, j;
        memcpy(plain, con, sizeof(con)); plain[0].lo = 0;
        check(pcpValid(con, 3) && !pcpValid(hr, 1) && pcpKeep(con, con, 3) && !pcpKeep(con, plain, 3) && !pcpSame(con, plain, 3),
              "hold: valid alone or with low nibbles, not with a put-back; a hold flag that moves is a new merge");
        hf[0].e = con; hf[0].n = 3; hf[0].cls = PCP_CLS_CONSOLE;
        n = pcpMerge(hf, 1, stock, NULL, 1, out, 64, NULL, PCP_NOWRAP);
        check(n == 4 && idx(out, n, 11, 0, 0x182) < 0 && out[0].val == 0x111 && out[0].lo == 0 && out[1].lo == (PCP_LO | 0x345)
              && out[3].line == 41 && out[3].val == stock[1],
              "hold: the pen colour stays on the lines after, the slot's next entry ends it (base one line later)");
        hf[1].e = (struct PcpEnt *)top; hf[1].n = 3; hf[1].cls = PCP_CLS_PICTURE;
        n = pcpMerge(hf, 2, stock, NULL, 0, out, 64, sr, PCP_NOWRAP);
        j = idx(out, n, 21, 0x60, 0x182);
        check(n == 8 && idx(out, n, 21, 0, 0x182) >= 0 && out[idx(out, n, 21, 0, 0x182)].val == 0x111 && j >= 0
              && out[j].val == 0x111 && idx(out, n, 22, 0, 0x182) < 0 && out[1].lo == 0 && out[n - 1].line == 41,
              "hold: the pen colour comes back after a picture's lines and at its put-back, not stock");
        con[0].val = 0x444;
        pcpFill(out, sr, n, stock, NULL, 0);
        check(out[idx(out, n, 21, 0, 0x182)].val == 0x444 && out[j].val == 0x444, "hold: a colour-only change reaches the restored pen");
        con[0].val = 0x111;
        for (j = 0; j < 60; j++) { big[j].line = 30; big[j].h = 8 + 4 * (j / 2); big[j].reg = 0x1a0 + 2 * (j & 1); big[j].val = j; big[j].lo = 0; }
        con[0].line = con[1].line = 30;
        hf[1].e = big; hf[1].n = 60;
        n = pcpMerge(hf, 2, stock, NULL, 0, bo, 160, NULL, PCP_NOWRAP);
        check(n > 0 && idx(bo, n, 30, 0, 0x182) < 0 && idx(bo, n, 31, 0, 0x182) >= 0 && bo[idx(bo, n, 31, 0, 0x182)].val == 0x111,
              "hold: a pen the line budget cut on a picture line shows from the next line");
    }
    {   /* v7 ownership (W240, W242): who frees a list */
        static const struct PcpCop w = { 0, 26, 64 }, mk = { 1, 0x1fe, PCP_MARK }, mv = { 1, 0x198, 0x345 }, en = { 0, 10000, 255 };
        struct CopIns l[6], was[6];
        WORD cn = 6;
        lib(&l[0], &w, 0); lib(&l[1], &mk, 1); lib(&l[2], &mv, 1); lib(&l[3], &mv, 1); lib(&l[4], &mv, 1); lib(&l[5], &en, 0);
        memcpy(was, l, sizeof(l));
        check(pcpRetire(l, &cn, l, l) == 1 && pcpRetire(l, &cn, (void *)0, l) == 1 && cn == 6 && !memcmp(l, was, sizeof(l)),
              "a list the registry took off the screen itself is freed");
        check(pcpRetire(l, &cn, was, l) == 0 && cn == 4 && pcpMarked(l, cn) && pcpKept(l, cn) && !memcmp(&l[3], &was[5], sizeof(l[0]))
              && !memcmp(l, was, 2 * sizeof(l[0])),
              "picture colours do not come back after QUIT: a list another program may put back is kept and blanked, not freed");
        check(!pcpKept(was, 6) && !pcpKept(was, 4), "only a blanked list is a later registry's to free");
    }
    /* v7 overlay band: one slot per ViewPort, BPLCON0 with one plane more */
    memset(s, 0, sizeof(s));
    s[2].bn = 8;
    check(pcpBandOf(s) == -1 && (s[2].owner = (struct Task *)&s[0], pcpBandOf(s) == 2) && pcpBpl0(0xa200, 2) == 0xb200
          && pcpBpl0(0x7201, 7) == 0x0211, "band: the one slot with lines owns it; BPLCON0 gets planes 0..d");

    /* v2 join: a version 1 registry or another ViewPort is refused, our own version joins */
    memset(s, 0, sizeof(s));
    check(pcpJoin(1, &s[0], &s[0], s) == -1 && pcpJoin(3, &s[0], &s[0], s) == -1 && pcpJoin(6, &s[0], &s[0], s) == -1
          && pcpJoin(PCP_VERSION, &s[0], &s[1], s) == -1
          && pcpJoin(PCP_VERSION, (void *)0, &s[0], s) == -1 && pcpJoin(PCP_VERSION, &s[0], &s[0], s) == 0,
          "join: version 1, 3 or 6, other or dropped ViewPort refused");

    printf(fails ? "[FAIL] pcptest: %d failed\n" : "[OK] pcptest passed\n", fails);
    return fails != 0;
}
