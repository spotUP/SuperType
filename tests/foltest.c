/* foltest.c -- host test of the follower's pure part (fVis, fLook): a fake 640x256 depth-2 planar screen,
   big-endian bytes as on the Amiga; build and run with `make foltest` */
#include <stdio.h>
#include <string.h>
#define FOL_HOST
#include "../follower.c"
#include "../piccopper.c"
#define CL_HOST
#define LASER_HOST
#define RB_HOST
#include "../rasterbars.c"
#include "../copperletters.c"   /* clMeasure: the paper rfProbe hands PICTURE (W217) */
#include "../laser.c"

#define SW 640
#define SH 256
#define BPR (SW / 8)
static UBYTE plane[2][BPR * SH + 4];   /* +4: bits16 reads up to 2 bytes past a row */
static UBYTE mask[40 * 8];
static int fails;

static void put(struct PView *v, int sx, int sy, int pen)
{
    int p;
    if (sx < 0 || sx >= SW || sy < 0 || sy >= SH) return;
    for (p = 0; p < v->depth; p++) {
        UBYTE *b = &v->pl[p][sy * BPR + (sx >> 3)], bit = (UBYTE)(0x80 >> (sx & 7));
        if ((pen >> p) & 1) *b |= bit; else *b &= (UBYTE)~bit;
    }
}

/* the picture as BltTemplate leaves it, at window row y; only rows inside the window's inner area */
static void draw(const struct PJob *j, struct PView *v, int y)
{
    int r, c;
    for (r = 0; r < j->h; r++)
        if (y + r >= v->top && y + r <= v->bot)
            for (c = 0; c < j->w; c++)
                put(v, v->wx + j->x + c, v->wy + y + r,
                    (j->mask[r * j->bpr + (c >> 3)] >> (7 - (c & 7))) & 1 ? j->fg : j->bg);
}

static void fill(struct PView *v, int x0, int y0, int x1, int y1, int noise)
{
    unsigned s = 12345;
    int x, y;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) { s = s * 1103515245u + 12345u; put(v, x, y, noise ? (int)(s >> 16) & 3 : 0); }
}

/* leaves large, pen-0-first values where the next call's locals go: an uninitialised count is not zero by luck */
static __attribute__((noinline)) void dirty(void)
{
    volatile LONG junk[256];
    int i;
    for (i = 0; i < 256; i++) junk[i] = 0x7000000 - i * 0x10000;
}

static void expect(const char *what, int got, int want)
{
    if (got != want) { printf("[FAIL] %s: got %d, want %d\n", what, got, want); fails++; }
    else printf("[OK]   %s\n", what);
}

/* every sampling phase must give the same answer */
static void look(const char *what, const struct PJob *j, const struct PView *v, int want, int wanty)
{
    WORD ph, ny, k, bad = 0;
    for (ph = 0; ph < 16; ph++) {
        ny = -999;
        k = fLook(j, v, ph, &ny);
        if (k != want || (want == F_MOVED && ny != wanty)) {
            if (!bad) printf("       phase %d: kind %d, y %d\n", ph, k, ny);
            bad = 1;
        }
    }
    expect(what, bad ? -1 : want, want);
}

int main(void)
{
    struct PJob j;
    struct PView v;
    unsigned s = 777;
    int i;
    WORD r0, r1, vw;
    for (i = 0; i < (int)sizeof(mask); i++) { s = s * 1103515245u + 12345u; mask[i] = (UBYTE)(s >> 16); }
    for (i = 0; i < 40; i++) mask[i * 8] |= 0x40;   /* no blank row: every row has ink in its first byte */
    memset(&j, 0, sizeof(j)); memset(&v, 0, sizeof(v));
    j.mask = mask; j.ms = sizeof(mask); j.x = 13; j.y = 30; j.w = 50; j.h = 40; j.bpr = 8; j.ry = 8;
    j.fg = 1; j.bg = 0;
    v.pl[0] = plane[0]; v.pl[1] = plane[1]; v.bpr = BPR; v.depth = 2; v.rows = SH;
    v.wx = 40; v.wy = 20; v.top = 11; v.bot = 200; v.right = 500;

    draw(&j, &v, j.y);
    look("drawn at an odd x: OK", &j, &v, F_OK, 0);

    fill(&v, 0, v.wy + j.y + 5, SW - 1, v.wy + j.y + 12, 0);
    look("rows 5..12 cleared: DAMAGED", &j, &v, F_DAMAGED, 0);

    fill(&v, 0, 0, SW - 1, SH - 1, 0);
    look("window cleared: GONE", &j, &v, F_GONE, 0);

    draw(&j, &v, j.y - 16);
    look("scrolled up two lines: MOVED", &j, &v, F_MOVED, j.y - 16);

    fill(&v, 0, 0, SW - 1, SH - 1, 0);
    j.y = 15; draw(&j, &v, j.y - 16);
    look("scrolled partly above the inner top: MOVED", &j, &v, F_MOVED, -1);
    j.y = 30;

    {   /* W229: a 2-plane picture (pens 1..3, mask nearly full) in a full Shell scrolls up one line: the old rows
           show the next line's pixels (still "some pen set") and the new bottom line is paper. That is MOVED, not
           DAMAGED: the damage redraw put it back in fg only and the copper never coloured it again */
        static UBYTE full[40 * 8];
        unsigned t = 99;
        int r, c, y0;
        struct PJob k = j;
        memset(full, 0xff, sizeof(full));
        k.mask = full; k.depth = 2; k.bg = 0; k.fg = 1;
        fill(&v, 0, 0, SW - 1, SH - 1, 0);
        for (r = 0; r < k.h; r++)
            for (c = 0; c < k.w; c++) { t = t * 1103515245u + 12345u; put(&v, v.wx + k.x + c, v.wy + k.y + r, 1 + (int)(t >> 16) % 3); }
        look("2-plane picture drawn: OK", &k, &v, F_OK, 0);
        y0 = v.wy + k.y - 8;   /* the scroll: every row up by ry, the vacated line in paper */
        for (r = y0; r < v.wy + v.bot - 8; r++)
            for (c = 0; c < BPR; c++) { plane[0][r * BPR + c] = plane[0][(r + 8) * BPR + c]; plane[1][r * BPR + c] = plane[1][(r + 8) * BPR + c]; }
        fill(&v, 0, v.wy + v.bot - 7, SW - 1, v.wy + v.bot, 0);
        look("2-plane picture scrolled up one line: MOVED", &k, &v, F_MOVED, k.y - 8);
        fill(&v, 0, v.wy + k.y - 8 + 5, SW - 1, v.wy + k.y - 8 + 12, 0);
        k.y -= 8; look("2-plane picture, rows 5..12 cleared: DAMAGED", &k, &v, F_DAMAGED, 0);
    }

    {   /* W230: the colours sat one line off for up to 0.2 s after each Enter: the per-frame probe must see a
           one-line scroll at once, and stay still while nothing changes or only text right of the picture does */
        struct FSnap sn;
        struct PJob k = j;
        int r, c, y0;
        k.w = 40;
        fill(&v, 0, 0, SW - 1, SH - 1, 1);   /* a picture-like noise everywhere */
        expect("probe: snapshot taken", fSnap(&k, &v, &sn), 16);
        expect("probe: nothing changed, no wake", fProbe(&sn), 0);
        for (r = v.wy + k.y; r < v.wy + k.y + k.h; r++) put(&v, v.wx + k.x + k.w + 3, r, 3);
        expect("probe: text right of the picture, no wake", fProbe(&sn), 0);
        y0 = v.wy + k.y - 8;
        for (r = y0; r < v.wy + v.bot - 8; r++)
            for (c = 0; c < BPR; c++) { plane[0][r * BPR + c] = plane[0][(r + 8) * BPR + c]; plane[1][r * BPR + c] = plane[1][(r + 8) * BPR + c]; }
        expect("probe: scrolled up one line, wake", fProbe(&sn), 1);
        expect("probe: still after the scroll, no wake", fProbe(&sn), 0);
    }

    fill(&v, 0, 0, SW - 1, SH - 1, 1);
    v.front = 1; look("other content, a layer in front: COVERED", &j, &v, F_COVERED, 0);
    v.front = 0; look("other content, nothing in front: GONE", &j, &v, F_GONE, 0);

    fill(&v, 0, 0, SW - 1, SH - 1, 0);
    v.wx = 101; v.wy = 33; draw(&j, &v, j.y);
    look("window moved, picture moved with it: OK", &j, &v, F_OK, 0);

    v.right = j.x + 20; fill(&v, v.wx + v.right + 1, 0, SW - 1, SH - 1, 1);
    look("narrower window, noise past its right edge: OK", &j, &v, F_OK, 0);
    expect("narrower window: visible width 21", fVis(&j, &v, j.y, &r0, &r1, &vw) && vw == 21, 1);
    v.right = 500;

    fill(&v, 0, 0, SW - 1, SH - 1, 0);
    v.wx = SW - j.x - 30; draw(&j, &v, j.y);
    look("picture past the screen's right edge: OK", &j, &v, F_OK, 0);
    expect("screen edge: visible width 30", fVis(&j, &v, j.y, &r0, &r1, &vw) && vw == 30, 1);
    v.wx = 40;

    v.bot = j.y - 1;
    look("picture below the inner area: GONE", &j, &v, F_GONE, 0);
    v.bot = 200;

    j.y = 15; fill(&v, 0, 0, SW - 1, SH - 1, 0); draw(&j, &v, j.y);
    expect("top clip: rows 0..39 visible", fVis(&j, &v, j.y, &r0, &r1, &vw) && r0 == 0 && r1 == 39, 1);
    j.y = 5; fill(&v, 0, 0, SW - 1, SH - 1, 0); draw(&j, &v, j.y);
    expect("top clip: first visible row 6", fVis(&j, &v, j.y, &r0, &r1, &vw) && r0 == 6, 1);
    look("partly above the inner top: OK", &j, &v, F_OK, 0);

    /* P6: a 2-plane blit (pens 1..3 where the mask is set, pen 0 elsewhere) is the picture, not other content */
    j.y = 30; j.depth = 2; fill(&v, 0, 0, SW - 1, SH - 1, 0);
    for (i = 0; i < j.h; i++) {
        int c;
        for (c = 0; c < j.w; c++)
            put(&v, v.wx + j.x + c, v.wy + j.y + i, (mask[i * j.bpr + (c >> 3)] >> (7 - (c & 7))) & 1 ? (c + i) % 3 + 1 : 0);
    }
    look("2-plane blit, pens 1..3: OK", &j, &v, F_OK, 0);
    j.depth = 1; look("same pixels as a 1-plane job: GONE", &j, &v, F_GONE, 0);
    j.depth = 2; fill(&v, 0, v.wy + j.y + 5, SW - 1, v.wy + j.y + 12, 0);
    look("2-plane, rows 5..12 cleared: DAMAGED", &j, &v, F_DAMAGED, 0);

    {   /* the PCHG fragment: per row pen 0 (back) and pens 1..3 from hb, put back from he: the window's columns only */
        static UWORD ct[40 * 3];
        static struct PcpEnt e[40 * 8 + 2];
        LONG n;
        for (i = 0; i < 40 * 3; i++) ct[i] = (UWORD)(0x1000 | i);   /* bit 12 must be cut */
        j.ctab = ct; j.cw = 3; j.back = 1; j.base[0] = 0x0123; j.hb = 0x40; j.he = 0xa0; j.lace = 0;
        n = fFrag(&j, 50, 2, 5, 640, e);
        expect("fragment: 4 rows x (4 pens + 4 put-backs)", (int)n, 32);
        expect("fragment: valid for piccopper", pcpValid(e, n), 1);
        expect("fragment: first entry pen 0 on line 52 at hb", e[0].line == 52 && e[0].h == 0x40 && e[0].reg == 0x180
               && e[0].val == 0x123, 1);
        expect("fragment: row 2 pen 3 = ctab[2 * 3 + 2]", e[3].reg == 0x186 && e[3].val == 8, 1);
        expect("picture colour does not touch the screen left of the window (no h 0 entry)", e[0].h && e[8].h, 1);
        expect("picture colour stops at the picture's right edge", e[4].h == 0xa0 && e[4].lo == PCP_REST
               && e[7].reg == 0x186 && e[7].lo == PCP_REST, 1);
        j.he = 0xe4;
        n = fFrag(&j, 50, 2, 2, 640, e);
        expect("fragment: no put-back past WAIT column 0xe2", (int)n, 4);
        j.he = 0xa0; j.lace = 1;
        n = fFrag(&j, 51, 0, 4, 640, e);   /* lines 51..55: odd first row on line 50, then 52 and 54 */
        expect("interlace: even lines only, odd first row on its pair", (int)n == 24 && e[0].line == 50
               && e[8].line == 52 && e[16].line == 54 && pcpValid(e, n), 1);
        /* BACKGROUND on a paper-8 console (vtcon): picBlit's 2-plane path draws value 0 in the paper pen, so base[0]
           and its put-back go to the paper's register, after pens 1..3 (ascending for pcpValid), not COLOR00 (W216) */
        j.lace = 0; j.bg = 8;
        n = fFrag(&j, 50, 2, 2, 640, e);
        expect("PCHG on a paper-8 console: back in the paper's register", (int)n == 8 && e[0].reg == 0x182
               && e[3].h == 0x40 && e[3].reg == 0x190 && e[3].val == 0x123 && e[7].h == 0xa0 && e[7].reg == 0x190
               && e[7].lo == PCP_REST && e[7].val == 0 && pcpValid(e, n), 1);
        j.bg = 0;
        j.lace = 0; j.back = 0; j.cw = 5;
        n = fFrag(&j, 0, 0, 0, 640, e);
        expect("fragment: no back, cw 5 capped to pens 1..3", (int)n == 6 && e[0].reg == 0x182 && e[1].val == 1, 1);
        /* STPC: strips one MOVE apart from hb in the ink pen, then the ink put back (PCP_REST); cut by the visible width and 0xe2 */
        j.ckind = 2; j.cw = 40; j.back = 1; j.fg = 1; j.sw = 16; j.hb = 0x40; j.sc = PCP_MOVE;
        n = fFrag(&j, 10, 0, 1, 64, e);
        expect("strip: 2 rows x (back + 4 strips + stock)", (int)n, 12);
        expect("strip: valid for piccopper", pcpValid(e, n), 1);
        expect("strip: spacing and values", e[1].h == 0x40 && e[1].reg == 0x182 && e[1].val == 0 && e[4].h == 0x4c
               && e[4].val == 3 && e[5].h == 0x50 && e[5].lo == PCP_REST && e[7].val == 40, 1);
        j.hb = 0xd8;
        n = fFrag(&j, 10, 0, 0, 640, e);
        expect("strip: 0xe2 cap, no stock past it", (int)n == 4 && e[3].h == 0xe0, 1);
        /* BACKGROUND on a paper-8 console (vtcon): the mask's 0 pixels are drawn in the paper pen (picBlit JAM2), so
           base[0] goes to the paper's register, not COLOR00 (the Workbench backdrop) (W215) */
        j.bg = 8; j.hb = 0x40;
        n = fFrag(&j, 10, 0, 0, 64, e);
        expect("strip on a paper-8 console: back in the paper's register", e[0].h == 0 && e[0].reg == 0x190
               && e[0].val == 0x123 && pcpValid(e, n), 1);
        j.bg = 0;
        /* strip colour starts on the bitplane strip, not 4 lores late (KS 1.3 rig 34, window left 6: picture at
           hires x 14, beam 136; the MOVE lands at 2 h + PCP_LEAD, so h 66, not 68) */
        expect("strip wait: copper colour starts on the picture's first column", PCP_WAITH(0x81, 14, 1), 66);
        expect("strip wait: colour lands at 2 h + lead = beam x", 2 * PCP_WAITH(0x81, 22, 1) + PCP_LEAD, PCP_BEAMX(0x81, 22, 1));
        j.ckind = 0;
        j.ctab = NULL;
    }
    {   /* W221, rig 33 (AGA, vtcon, fl.iff 640 px): each line's copper work must fit one scanline. A put-back MOVE costs
           4 on AGA (LOCT pair): 1 WAIT + 3 run + 38 strips + 16 put-back = 58 > PCP_LINEMOVES ran into the next line
           and every line started later, the colours slanted across the picture */
        static UWORD ct[43];
        static struct PcpEnt e[64];
        LONG n, q, cost;
        WORD a;
        for (i = 0; i < 43; i++) ct[i] = (UWORD)(i * 37 & 0xfff);
        for (a = 0; a < 2; a++) {
            memset(&j, 0, sizeof(j));
            j.ctab = ct; j.ckind = 3; j.depth = 2; j.crun = 7; j.ccyc = 0x31; j.aga = (UBYTE)a;
            j.cw = 43; j.sw = 16; j.hb = 0x4c; j.he = 0x40; j.sc = PCP_MOVE;   /* the rig's numbers: x 4, window at 0 */
            n = fFrag(&j, 70, 0, 0, 640, e);
            for (cost = 1, q = 0; q < n; q++) cost += e[q].lo == PCP_REST ? (a ? 4 : 1) : 1;
            for (i = 0, q = 0; q < n; q++) i += e[q].lo == PCP_REST;
            /* no put-back. AGA (W227): the pens at h 0, so the merge owes no base; a second WAIT for the strips.
               OCS (strips past 0xe2): piccopper writes stock pens 0..3 at h 0 of the next line */
            if (!i) cost += a ? 1 : 4;
            expect(a ? "method C, AGA: a line's copper time (WAIT, run, strips, 24-bit put-back) fits one scanline"
                     : "method C, OCS: a line's copper time (WAIT, run, strips, put-back) fits one scanline",
                   cost <= PCP_LINEMOVES - 4, 1);   /* W222: 4 MOVEs spare for DMA-stolen copper slots */
            if (a) expect("method C, AGA, 40 strips: no put-back, 4 pens at h 0, every strip up to 0xe2 (W227)",
                          !i && n == 4 + 38 && !e[3].h && e[4].h == 0x4c && e[n - 1].h == 0xe0, 1);
            if (!a) expect("method C, OCS, 40 strips: run before hb as before", e[0].h == 0x40 && e[3].h == 0x4c, 1);
            expect("method C: valid for piccopper", pcpValid(e, n), 1);
        }
        j.ctab = NULL; j.ckind = 0;
    }
    {   /* W250, rig 34 (A500 OCS, hires 4 planes, fl.iff): no mid-line copper slot, so method C puts every pen at h 0,
           no strips, no put-back; a cycled pen gets the mean of its strips */
        static UWORD ct[43];
        static struct PcpEnt e[64];
        LONG n, q, ok;
        for (i = 0; i < 43; i++) ct[i] = (UWORD)(i < 3 ? 0x111 * i : (i & 1 ? 0x0f0 : 0x00f));
        memset(&j, 0, sizeof(j));
        j.ctab = ct; j.ckind = 3; j.depth = 2; j.crun = 7; j.ccyc = 0x31; j.nomid = 1;
        j.cw = 43; j.sw = 16; j.hb = 0x4c; j.he = 0x40; j.sc = PCP_MOVE;
        n = fFrag(&j, 70, 0, 0, 640, e);
        for (ok = 1, q = 0; q < n; q++) if (e[q].h || e[q].lo == PCP_REST) ok = 0;
        expect("method C, no mid-line copper: 4 pens, all at h 0, no put-back (W250)", ok && n == 4, 1);
        for (ok = 0, q = 0; q < n; q++) if (e[q].reg == 0x186 && e[q].val == 0x088) ok = 1;
        expect("method C, no mid-line copper: cycled pen 3 gets the mean strip colour (W250)", ok, 1);
        expect("method C, no mid-line copper: valid for piccopper", pcpValid(e, n), 1);
        /* W250b: the h 0 MOVEs recolour the whole scanline; with the picture in pens 12..15 the window frame and
           Shell text (pens 0..3) keep their colours */
        j.pb = 12; j.bg = 0;
        n = fFrag(&j, 70, 0, 0, 640, e);
        for (ok = 1, q = 0; q < n; q++) if (e[q].h || e[q].reg < 0x198 || e[q].reg > 0x19e) ok = 0;
        expect("method C, no mid-line copper: picture pens off the window frame, 12..15 only (W250b)", ok && n == 4, 1);
        for (ok = 0, q = 0; q < n; q++) if (e[q].reg == 0x19e && e[q].val == 0x088) ok = 1;
        expect("method C, no mid-line copper: value 3 in pen 15 gets the mean strip colour (W250b)", ok, 1);
        expect("method C, no mid-line copper, pens 12..15: valid for piccopper", pcpValid(e, n), 1);
        j.ctab = NULL; j.ckind = 0; j.pb = 0;
    }
    {   /* PIC_CLINE (method C, 2 planes): run pens before hb, 40 strips cycling pens, pens 0..3 put back; C1 and C2 */
        static UWORD ct[2 * 43];
        static struct PcpEnt e[2 * 49];
        static const UWORD runs[2] = { 7, 11 }, cycs[2] = { 0x31, 0x322 };
        LONG n, q;
        WORD v, row, k, nr, ok, moves, rest;
        for (i = 0; i < 2 * 43; i++) ct[i] = (UWORD)(0x1000 | (i * 37 & 0xfff));   /* bit 12 must be cut */
        for (v = 0; v < 2; v++) {
            memset(&j, 0, sizeof(j));
            j.ctab = ct; j.ckind = 3; j.depth = 2; j.crun = runs[v]; j.ccyc = cycs[v]; nr = 3;
            j.cw = (UWORD)(nr + 40); j.sw = 16; j.hb = 0x30; j.he = 0x20; j.sc = PCP_MOVE;
            n = fFrag(&j, 20, 0, 1, 640, e);
            expect(v ? "method C2: 2 rows x (3 run + 40 strips + 4 put-back)" : "method C1: 2 rows x (3 run + 40 strips + 4 put-back)", (int)n, 2 * 47);
            expect("method C: valid for piccopper", pcpValid(e, n), 1);
            for (row = 0, ok = 1; row < 2; row++) {
                const struct PcpEnt *r = e + row * 47;
                const UWORD *c = ct + row * 43;
                for (moves = 0, q = 0; q < n; q++) moves += e[q].line == 20 + row;
                if (moves > PCP_LINEMOVES) ok = 0;
                for (k = 0, q = 0; k < 4; k++)   /* run: pens of crun ascending, values from the row's run words, one MOVE before hb */
                    if (runs[v] >> k & 1) { if (r[q].reg != 0x180 + 2 * k || r[q].val != (c[q] & 0xfff) || r[q].h != 0x30 - 3 * PCP_MOVE) ok = 0; q++; }
                for (k = 0; k < 40; k++) {   /* strip k sets pen cyc[k % n] to the row's word nr + k at hb + k MOVEs */
                    WORD pen = (WORD)((cycs[v] >> (4 + 4 * (k % (cycs[v] & 15)))) & 15);
                    if (r[nr + k].reg != 0x180 + 2 * pen || r[nr + k].val != (c[nr + k] & 0xfff) || r[nr + k].h != 0x30 + k * PCP_MOVE) ok = 0;
                }
                for (k = 0, rest = 0; k < 4; k++)   /* the right edge: all 4 pens back to the line's base */
                    rest += r[nr + 40 + k].lo == PCP_REST && r[nr + 40 + k].reg == 0x180 + 2 * k && r[nr + 40 + k].h == 0x30 + 40 * PCP_MOVE;
                if (rest != 4) ok = 0;
            }
            expect(v ? "method C2: MOVEs per line within budget, palette per strip, put-back at the right edge"
                     : "method C1: MOVEs per line within budget, palette per strip, put-back at the right edge", ok, 1);
        }
        {   /* W213: value 0 is the paper pen (8 on vtcon), not pen 0 (the backdrop): its run and put-back go to 0x190 */
            WORD r0 = 0, p0 = 0, z = 0;
            j.bg = 8; j.hb = 0x30;
            n = fFrag(&j, 20, 0, 0, 640, e);
            for (q = 0; q < n; q++) {
                if (e[q].reg == 0x180) z++;
                if (e[q].reg == 0x190) { if (e[q].lo == PCP_REST) p0++; else r0++; }
            }
            expect("method C on a paper-8 console: picture background in the paper pen, pen 0 untouched", r0 == 1 && p0 == 1 && !z && pcpValid(e, n), 1);
            j.bg = 0;
        }
        {   /* W217: the real console chain. vtcon draws its paper in pen 8 and keeps cu_BgPen 0, so the job's bg is the
               measured paper (rfProbe -> clMeasure -> rfPaper -> picBlit p->paper -> j->bg). An uninitialised count made
               it pen 0, so the W213 paper register was never used: the rig's copper wrote 0x180, never 0x190 */
            static UBYTE pb[4][16 * 8];
            UBYTE *pl[4];
            WORD bg = -1, r0 = 0, z = 0;
            for (q = 0; q < 4; q++) pl[q] = pb[q];
            memset(pb[3], 0xff, sizeof pb[3]);   /* a 4-plane window area in paper pen 8 */
            pb[0][20] = pb[1][20] = pb[0][37] = pb[1][37] = 0x3c;   /* text pixels in pen 11 */
            dirty();
            clMeasure(pl, 4, 16, 0, 8, 0, 15, 0, &bg);
            expect("vtcon console: measured paper is pen 8", bg, 8);
            j.bg = (UBYTE)bg; j.hb = 0x30;
            n = fFrag(&j, 20, 0, 0, 640, e);
            for (q = 0; q < n; q++) { if (e[q].reg == 0x180) z++; if (e[q].reg == 0x190 && e[q].lo != PCP_REST) r0++; }
            expect("vtcon console: method C value 0 in the measured paper's register, COLOR00 untouched", r0 == 1 && !z, 1);
            j.bg = 0;
        }
        j.hb = 0x24;   /* the run clamped to the window's first WAIT (he) */
        n = fFrag(&j, 20, 0, 0, 640, e);
        expect("method C: run never left of the window", e[0].h == 0x20 && e[2].h == 0x20, 1);
        {   /* W219: a Shell window at x 0 (rig eye check, 640x230 at 0/12), the picture at its 4-pixel border, hires,
               paper pen 8. fShow's hb rounds down, he up: hb 0x3e < he 0x40, the run clamped to he went after the
               first strip, pcpValid refused, and the picture fell back to stock pens ("copper colour is used by
               another program") */
            WORD diw = 0x81, res = 1, wx = 0, px = 4;
            j.hb = PCP_WAITH(diw, wx + px, res);
            j.he = (UWORD)(((PCP_BEAMX(diw, wx, res) - PCP_LEAD + 3) >> 2) << 1);
            j.bg = 8;
            n = fFrag(&j, 20, 0, 1, 640, e);
            expect("method C, window at the screen's left edge: picture colours valid for piccopper", pcpValid(e, n), 1);
            expect("method C, window at the screen's left edge: run inside the window", e[0].h >= j.he, 1);
            j.bg = 0; j.he = 0x20;
        }
        {   /* W225 (rig 33): beam line 255 ends before graphics' wrap WAIT (255, 0xde), else no line below it gets
               colours (the picture's bottom); the other lines keep every strip the line's time allows, from hb */
            WORD q, ln, cost[3] = { 0, 0, 0 }, h0[3] = { 0, 0, 0 }, st[3] = { 0, 0, 0 };
            j.hb = 0x3e; j.he = 0; j.bg = 8; j.aga = 1; j.wrap = 212;   /* line 211 is beam line 255 */
            n = fFrag(&j, 210, 0, 2, 640, e);
            for (q = 0; q < n; q++) {
                ln = (WORD)(e[q].line - 210);
                if (!cost[ln]) h0[ln] = (WORD)e[q].h;
                cost[ln] += e[q].lo == PCP_REST ? 4 : 1;
                if (e[q].h && e[q].lo != PCP_REST) st[ln]++;
            }
            expect("method C: every line of the fragment valid for piccopper", pcpValid(e, n), 1);
            /* W227: 40 strips on AGA, so no put-back: 4 pens at h 0, the strips from hb */
            expect("method C: beam line 255 ends before the wrap WAIT", j.hb + (st[1] + 4) * PCP_MOVE <= 0xde && !h0[1], 1);
            expect("method C: beam line 255 keeps its strips", st[1] > 30, 1);
            expect("method C: lines beside it keep the full strip count", st[0] == st[2] && st[0] == 40 && cost[0] + 2 <= PCP_LINEMOVES - 4, 1);
            j.aga = 0;   /* OCS: the put-back fits, so beam line 255 keeps it and loses strips */
            n = fFrag(&j, 211, 0, 0, 640, e);
            expect("method C, OCS: beam line 255 keeps its put-back and ends before the wrap WAIT",
                   e[n - 1].lo == PCP_REST && e[n - 1].h + PCP_MOVE <= 0xde && pcpValid(e, n), 1);
            j.bg = 0; j.he = 0x20; j.wrap = 0;
        }
        {   /* W227 (rig 33: AGA, 24-bit stock pens, 39 strips, paper pen 15): the 16-MOVE put-back left 32 strips, the
               right 110 pixels showed stock pens. No put-back on such a picture: every pen at h 0, all 39 strips, and
               the merge gives the stock back only on the line after the last picture line */
            static struct PcpEnt o[2 * 43 + 8];
            static UWORD stock[32], slo[32];
            struct PcpFrag f;
            LONG m;
            WORD q, b = 0, s = 0, z = 0;
            j.cw = 3 + 39; j.hb = 0x40; j.he = 0; j.bg = 15; j.aga = 1; j.wrap = 0; j.crun = 7; j.ccyc = 0x31;
            n = fFrag(&j, 70, 0, 1, 624, e);
            for (q = 0; q < n; q++) { s += e[q].h > 0; z += e[q].lo == PCP_REST; }
            expect("W227: 2 lines x (4 pens at h 0 + 39 strips), no put-back", n == 2 * 43 && s == 2 * 39 && !z && pcpValid(e, n), 1);
            expect("W227: pens 1, 2, 3 and the paper at h 0, pen 3 with its first strip's colour",
                   e[0].reg == 0x182 && e[1].reg == 0x184 && e[2].reg == 0x186 && e[3].reg == 0x19e && !e[3].h
                   && e[2].val == (ct[3] & 0xfff) && e[3].val == (ct[0] & 0xfff) && e[4].h == 0x40 && e[42].h == 0x40 + 38 * PCP_MOVE, 1);
            f.e = e; f.n = n; f.cls = PCP_CLS_PICTURE;
            m = pcpMerge(&f, 1, stock, slo, 1, o, 2 * 43 + 8, NULL, PCP_NOWRAP);
            for (q = 0; q < m; q++) b += o[q].line == 72 && !o[q].h;
            expect("W227: merged, no base between picture lines, the 4 stock pens at h 0 of the line after the last", m == n + 4 && b == 4, 1);
            expect("W227: a line is 2 WAITs + 43 MOVEs, 4 spare (W222)", 2 + 43 <= PCP_LINEMOVES - 4, 1);
            j.cw = 43; j.hb = 0x30; j.he = 0x20; j.bg = 0; j.aga = 0; j.crun = runs[1]; j.ccyc = cycs[1];
        }
        j.hb = 0x90;   /* strips past 0xe2 dropped, no put-back on the line */
        n = fFrag(&j, 20, 0, 0, 640, e);
        expect("method C: 0xe2 cap", (int)n == 3 + 21 && e[n - 1].h == 0xe0, 1);
        memset(&j, 0, sizeof(j));
    }
    {   /* PIC_CSLINE (W187, 16 colours): per row the obtained pens (ccyc nibbles) at h 0, no put-back, budget kept */
        static UWORD ct[3 * 4];
        static struct PcpEnt e[3 * 4];
        LONG n;
        for (i = 0; i < 3 * 4; i++) ct[i] = (UWORD)(0x1000 | (i * 291 & 0xfff));   /* bit 12 must be cut */
        memset(&j, 0, sizeof(j));
        j.ctab = ct; j.ckind = 4; j.cw = 3; j.ccyc = 0xd75; j.depth = 4;   /* pens 5, 7, 13 */
        n = fFrag(&j, 30, 1, 3, 640, e);
        expect("16-colour per line: 3 rows x 3 pens", (int)n, 9);
        expect("16-colour per line: valid for piccopper", pcpValid(e, n), 1);
        expect("16-colour per line: row 1 pens 5, 7, 13 at h 0 from ctab[3..5], no put-back",
               e[0].line == 31 && e[0].h == 0 && e[0].reg == 0x18a && e[0].val == (ct[3] & 0xfff) && e[1].reg == 0x18e
               && e[2].reg == 0x19a && e[2].val == (ct[5] & 0xfff) && e[8].line == 33 && !e[0].lo && !e[8].lo
               && 3 <= PCP_LINEMOVES, 1);
        j.cw = 1;
        n = fFrag(&j, 30, 0, 0, 640, e);
        expect("16-colour per line: 1 pen, 1 MOVE", (int)n == 1 && e[0].reg == 0x18a, 1);
        memset(&j, 0, sizeof(j));
    }

    printf(fails ? "[ERROR] %d failure(s)\n" : "[OK] all follower cases\n", fails);
    return fails != 0;
}
