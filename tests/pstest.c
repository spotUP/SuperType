/* host self-check of picture method S (W174): palette reduction to the pens a screen gives, Floyd-Steinberg dither
   into planes of screen depth. Checks pen count, every pixel a fixed or given pen, exact colours when they fit, and
   the mean error of 4x4 block averages against the source */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PIC_HOST
#include "../picture.c"

static unsigned char ilbm[400000];
static int il;
static void b8(int v) { ilbm[il++] = (unsigned char)v; }
static void b16(int v) { b8(v >> 8); b8(v); }
static void b32(int v) { b16(v >> 16); b16(v); }
static void tag(const char *t) { b8(t[0]); b8(t[1]); b8(t[2]); b8(t[3]); }
static void put32(int at, int v) { ilbm[at] = v >> 24; ilbm[at + 1] = v >> 16; ilbm[at + 2] = v >> 8; ilbm[at + 3] = v; }

static int W, H;
static unsigned char cmap[256][3];
static int (*colf)(int, int);
static int grad(int x, int y) { return (x * 255 / (W - 1) + y * 3) & 255; }   /* index into a smooth CMAP */
static int few(int x, int y) { return ((x >> 3) + (y >> 3)) % 6; }
static int vgrad(int x, int y) { return (y * 4 + (x >> 4)) & 255; }   /* colour follows the row: what per-line pens are for */

/* raw ILBM, planes planes, one mask plane after each row when mp */
static void build(int planes, int mp)
{
    int sizeAt, bodyAt, y, p, x, bpr = ((W + 15) / 16) * 2, n = 1 << planes;
    il = 0;
    tag("FORM"); sizeAt = il; b32(0); tag("ILBM");
    tag("BMHD"); b32(20); b16(W); b16(H); b16(0); b16(0); b8(planes); b8(mp); b8(0); b8(0); b16(0); b8(10); b8(11); b16(320); b16(200);
    tag("CMAP"); b32(3 * n); for (x = 0; x < n; x++) { b8(cmap[x][0]); b8(cmap[x][1]); b8(cmap[x][2]); }
    tag("BODY"); bodyAt = il; b32(0);
    for (y = 0; y < H; y++)
        for (p = 0; p < planes + mp; p++) {
            unsigned char row[256] = { 0 };
            for (x = 0; x < W; x++) if (p < planes && (colf(x, y) >> p) & 1) row[x >> 3] |= 0x80 >> (x & 7);
            for (x = 0; x < bpr; x++) b8(p < planes ? row[x] : 0x5a);
        }
    put32(bodyAt, il - bodyAt - 4);
    if (il & 1) b8(0);
    put32(sizeAt, il - 8);
}

static struct PicS S;
static unsigned char cache[32768];

static int penAt(const UBYTE *pl, LONG st, int bpr, int depth, int x, int y)
{
    int d, pen = 0;
    for (d = 0; d < depth; d++) if (pl[d * st + y * bpr + (x >> 3)] & (0x80 >> (x & 7))) pen |= 1 << d;
    return pen;
}

/* the screen: ncol colours known (default 4: black, white, grey, blue), mine[pen] = free, obtained by this run.
   Fixed targets = every known pen not mine (picFixed); the pens given = the mine ones, then those past ncol, in order */
static int ncol = 4, npen;   /* npen: distinct pens in the last run's output */
static UBYTE scol[256][3] = { { 0, 0, 0 }, { 255, 255, 255 }, { 136, 136, 136 }, { 0, 0, 170 } }, mine[256];
static int lines;   /* W187: the k given pens change per row (picLines) instead of one static palette */
static UWORD lt[3 * 256];
static int fail, gcalls, gnext;   /* W218: fakeGet refuses every other pen asked */
static LONG fakeGet(const UBYTE *rgb, void *ctx)
{
    (void)rgb; (void)ctx;
    if (gcalls++ & 1) return -1;
    while (gnext < ncol && !mine[gnext]) gnext++;
    return gnext++;
}

/* the colour target i shows on row y: a line target's from lt, else the static one */
static int tcol(int i, int y, int t)
{
    int b = S.n - S.nl;
    return i >= b ? ((lt[y * S.nl + i - b] >> (8 - 4 * t)) & 15) * 17 : S.rgb[i][t];
}

/* k pens asked; returns the 4x4 mean error */
static double run(int planes, int mp, int k, int depth, int bits12, int exact)
{
    struct Pic p;
    static ULONG cnt[256], wk[4 * PICS_MAX];
    static WORD err[6 * 1100];
    static UBYTE idx[1100], tmp[200], pl[8 * 128 * 256];
    int i, x, y, bpr, got, pen, t, u, v, f, g, tg[256];
    LONG st;
    double e = 0;
    UBYTE seen[256] = { 0 };
    npen = 0;
    build(planes, mp);
    assert(!picParse(ilbm, il, &p, NULL, 0));
    assert(p.ncm == 1 << planes && p.mplane == mp);
    S.cache = cache; memset(cache, 0xff, sizeof(cache));
    S.nl = 0x7777; S.lt = NULL;   /* W231: picSPrep's block is not cleared; picFixed must reset nl itself */
    picFixed(&S, scol[0], mine, ncol);
    assert(S.nl == 0);
    for (i = 0, g = 0; i < ncol; i++) g += !mine[i];
    assert(S.n == g); f = S.n;
    for (i = 0; i < f; i++) assert(!mine[S.pen[i]] && !memcmp(S.rgb[i], scol[S.pen[i]], 3));   /* shared: as on screen */
    if (lines) { assert(!picLines(&p, &S, k, lt, wk, idx, tmp)); got = k; assert(S.nl == k && S.lt == lt); }
    else { assert(!picHist(&p, cnt, idx, tmp)); got = picPalette(&p, cnt, &S, k, bits12, wk); }
    assert(got <= k && S.n == f + got);
    if (fail) {   /* W218: picObtain with every other ObtainPen refused: refused targets go, fixed ones stay */
        UBYTE was[PICS_MAX][3];
        memcpy(was, S.rgb, sizeof(was)); gcalls = 0; gnext = 0;
        assert(picObtain(&S, (UWORD)f, fakeGet, NULL) == f + (got + 1) / 2 && S.n == f + (got + 1) / 2);
        for (i = 0; i < S.n; i++) assert(!memcmp(S.rgb[i], was[i < f ? i : f + 2 * (i - f)], 3));
    } else
    for (i = f, g = 0; i < S.n; i++) { while (g < ncol && !mine[g]) g++; S.pen[i] = g++; }
    for (i = 0; i < 256; i++) tg[i] = -1;
    for (i = 0; i < S.n; i++) { assert(tg[S.pen[i]] < 0); tg[S.pen[i]] = i; }   /* one target per pen */
    for (i = f; bits12 && i < S.n; i++) for (t = 0; t < 3; t++) assert(S.rgb[i][t] % 17 == 0);
    bpr = p.bpr; st = (LONG)bpr * p.h;
    memset(pl, 0, st * depth);
    assert(!picDither(&p, &S, pl, depth, st, err, idx, tmp));
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
        pen = penAt(pl, st, bpr, depth, x, y);
        assert(tg[pen] >= 0);   /* a fixed pen or a given one, never another */
        npen += !seen[pen]; seen[pen] = 1;
        if (exact) for (t = 0; t < 3; t++) assert(tcol(tg[pen], y, t) == cmap[colf(x, y)][t]);
    }
    for (y = 0; y + 4 <= H; y += 4) for (x = 0; x + 4 <= W; x += 4) for (t = 0; t < 3; t++) {
        int a = 0, b = 0;
        for (v = 0; v < 4; v++) for (u = 0; u < 4; u++) {
            a += tcol(tg[penAt(pl, st, bpr, depth, x + u, y + v)], y + v, t); b += cmap[colf(x + u, y + v)][t];
        }
        e += abs(a - b) / 16.0;
    }
    return e / ((W / 4) * (H / 4) * 3);
}

int main(void)
{
    int i;
    double e16, e256;
    for (i = 0; i < 256; i++) { cmap[i][0] = i; cmap[i][1] = (i * 3) & 255; cmap[i][2] = 255 - i; }
    W = 160; H = 64; colf = grad;
    e16 = run(8, 0, 12, 4, 1, 0);          /* 16-colour OCS screen: 4 fixed + 12 pens, 12-bit */
    printf("pstest: 256 colours to 16 pens (12-bit), 4x4 mean error %.2f\n", e16);
    assert(e16 < 10.0);
    e256 = run(8, 1, 247, 8, 0, 0);        /* AGA 256: 247 pens, a mask plane to skip */
    printf("pstest: 256 colours to 251 pens (24-bit), 4x4 mean error %.2f\n", e256);
    assert(e256 < 2.0 && e256 <= e16);
    W = 96; H = 40; colf = few;
    for (i = 0; i < 8; i++) { cmap[i][0] = 30 * i; cmap[i][1] = 200 - 20 * i; cmap[i][2] = (i & 1) * 255; }
    run(3, 0, 12, 4, 0, 1);                /* 6 used colours fit 12 pens: exact */
    W = 160; H = 64; colf = grad;
    for (i = 0; i < 256; i++) { cmap[i][0] = i; cmap[i][1] = (i * 3) & 255; cmap[i][2] = 255 - i; }
    fail = 1; e256 = run(8, 0, 247, 8, 0, 0); fail = 0;   /* W218: half the pens refused, never drawn */
    printf("pstest: half of 247 pens refused, every pixel a fixed or obtained pen, 4x4 mean error %.2f\n", e256);
    W = 96; H = 40; colf = few;
    for (i = 0; i < 8; i++) { cmap[i][0] = 30 * i; cmap[i][1] = 200 - 20 * i; cmap[i][2] = (i & 1) * 255; }
    /* W183: 16-colour Workbench whose console holds pens: 0, 2 or 10 free. Never fails; the shared colours are
       read-only targets, every pixel one of the 16 pens, more free pens never make it worse */
    {
        double e[3];
        int fr[3] = { 0, 2, 10 }, j;
        for (i = 0; i < 256; i++) { cmap[i][0] = i; cmap[i][1] = (i * 3) & 255; cmap[i][2] = 255 - i; }
        W = 160; H = 64; colf = grad; ncol = 16;
        for (i = 4; i < 16; i++) { scol[i][0] = 17 * i; scol[i][1] = (UBYTE)(255 - 13 * i); scol[i][2] = (UBYTE)(40 * (i & 3)); }
        for (j = 0; j < 3; j++) {
            memset(mine, 0, sizeof(mine));
            for (i = 0; i < fr[j]; i++) mine[15 - i] = 1;   /* the free pens are the top ones */
            e[j] = run(8, 0, fr[j], 4, 1, 0);
            assert(S.n == 16);   /* 16 - free shared + free obtained */
            assert(npen >= 8);   /* dithered over the screen's colours, not one solid pen */
            printf("pstest: 16-colour screen, %d pens free, %d pens drawn, 4x4 mean error %.2f\n", fr[j], npen, e[j]);
        }
        assert(e[0] < 40.0 && e[1] <= e[0] + 0.5 && e[2] <= e[1] + 0.5 && e[2] < 10.0);
    }
    /* W187: the same 16-colour screen, 1 or 3 pens free, those pens recoloured per line (picLines): never worse than
       static S with the same pens, and the line colours 12-bit (what the copper shows) */
    {
        int fr[2] = { 1, 3 }, j, y;
        double es, el;
        colf = vgrad;
        for (j = 0; j < 2; j++) {
            memset(mine, 0, sizeof(mine));
            for (i = 0; i < fr[j]; i++) mine[15 - i] = 1;
            lines = 0; es = run(8, 0, fr[j], 4, 1, 0);
            lines = 1; el = run(8, 0, fr[j], 4, 1, 0);
            for (y = 0; y < H * fr[j]; y++) assert(lt[y] <= 0xfff);
            printf("pstest: 16-colour screen, %d pens free, static S 4x4 mean error %.2f, per line %.2f\n", fr[j], es, el);
            assert(el < es);
        }
        lines = 0;
    }
    printf("pstest: PASS\n");
    return 0;
}
