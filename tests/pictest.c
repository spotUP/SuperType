/* host self-check of picture.c: ILBM reader (ByteRun1, raw, odd chunk pad, mask plane, pad bits) and the text
   stream, rendered by a small console model (CSI y/x/K/m/C/H, CR, FF) and compared on the 2-pixel grid */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PIC_HOST
#include "../picture.c"
#include "picstream_old.h"

static unsigned char ilbm[65536];
static int il;
static void b8(int v) { ilbm[il++] = (unsigned char)v; }
static void b16(int v) { b8(v >> 8); b8(v); }
static void b32(int v) { b16(v >> 16); b16(v); }
static void tag(const char *t) { b8(t[0]); b8(t[1]); b8(t[2]); b8(t[3]); }

/* a picture w x h, planes planes (+ mask plane), pixel colour col(x, y) */
static int W, H;
static int col(int x, int y) { return (x / 5 + y / 3) % 4 == 0 ? 0 : ((x * 7 + y * 13) % 11 < 5 ? 0 : 1 + (x + y) % 3) | (x > 20 && x < 30 && y > 4 ? 3 : 0); }

/* colour fixtures: cmap4 writes a 4-pen CMAP (else the old 2-pen one); xch/xl is one more chunk, written before
   BODY, or after it with xpost (so it can be cut short by the file end) */
static int cmap4, xpost, xl;
static unsigned char xch[1024];
static void build(int w, int h, int planes, int comp, int maskplane)
{
    int sizeAt, bodyAt, y, p, x, bpr = ((w + 15) / 16) * 2;
    unsigned char rowb[256];
    W = w; H = h; il = 0;
    tag("FORM"); sizeAt = il; b32(0); tag("ILBM");
    tag("ANNO"); b32(3); b8('a'); b8('b'); b8('c'); b8(0);   /* odd chunk: pad byte */
    tag("BMHD"); b32(20); b16(w); b16(h); b16(0); b16(0); b8(planes); b8(maskplane); b8(comp); b8(0);
    b16(0); b8(10); b8(11); b16(320); b16(200);
    if (cmap4) { tag("CMAP"); b32(12); b16(0); b16(0x0011); b16(0x2233); b16(0x4455); b16(0x6677); b16(0x8899); }
    else { tag("CMAP"); b32(6); b32(0); b16(0xfff); }
    if (xl && !xpost) { memcpy(ilbm + il, xch, xl); il += xl; }
    tag("BODY"); bodyAt = il; b32(0);
    for (y = 0; y < h; y++)
        for (p = 0; p < planes + maskplane; p++) {
            memset(rowb, 0, bpr);
            for (x = 0; x < bpr * 8; x++)   /* bits past w are junk on purpose: the reader must clear them */
                if (x >= w ? (x + p) & 1 : p < planes ? (col(x, y) >> p) & 1 : 1) rowb[x >> 3] |= 0x80 >> (x & 7);
            if (!comp) { for (x = 0; x < bpr; x++) b8(rowb[x]); continue; }
            for (x = 0; x < bpr; ) {   /* ByteRun1: repeats of 3+, else literals */
                int k = 1, j;
                while (x + k < bpr && rowb[x + k] == rowb[x] && k < 128) k++;
                if (k >= 3) { b8(1 - k); b8(rowb[x]); x += k; continue; }
                for (j = x; j < bpr && j - x < 128 && !(j + 2 < bpr && rowb[j] == rowb[j + 1] && rowb[j] == rowb[j + 2]); j++) ;
                if (j == x) j = x + 1;
                b8(j - x - 1); while (x < j) b8(rowb[x++]);
            }
        }
    x = il - bodyAt - 4; ilbm[bodyAt] = x >> 24; ilbm[bodyAt + 1] = x >> 16; ilbm[bodyAt + 2] = x >> 8; ilbm[bodyAt + 3] = x;
    if (x & 1) b8(0);
    if (xl && xpost) { memcpy(ilbm + il, xch, xl); il += xl; }
    x = il - 8; ilbm[sizeAt] = x >> 24; ilbm[sizeAt + 1] = x >> 16; ilbm[sizeAt + 2] = x >> 8; ilbm[sizeAt + 3] = x;
}

/* fake 8x8 font, chars 32..200: ' ' blank, others get a top row per nibble (5 and 10 have none) and junk below;
   one char has a full top row but junk below (not solid), so the skip logic must not trust it */
#define LO 32
#define HI 200
#define NC (HI - LO + 1)
static unsigned char fdata[8][NC];
static unsigned short floc[2 * NC];
static void font(void)
{
    int c, r;
    memset(fdata, 0, sizeof(fdata));
    for (c = LO; c <= HI; c++) {
        int i = c - LO, n = (c - 'A') & 15;
        floc[2 * i] = (unsigned short)(i * 8); floc[2 * i + 1] = 8;
        if (c == ' ') continue;
        if (c >= 'A' && c < 'A' + 16 && n != 5 && n != 10 && n != 0) {
            fdata[0][i] = dbl[n];
            for (r = 1; r < 8; r++) fdata[r][i] = (unsigned char)(n * 37 + r * 11 + c);
        } else for (r = 0; r < 8; r++) fdata[r][i] = (unsigned char)(c * 3 + r * 5 | 0x24);   /* other junk glyphs */
    }
}

/* console model */
#define SW 1024
#define SH 400
static unsigned char scr[SH][SW];
static int top, left, colm, inv, endRow, DX = 4, DY = 11;
static unsigned char sbuf[1 << 20];
static int sl;
static void sput(UBYTE c) { assert(sl < (int)sizeof(sbuf)); sbuf[sl++] = c; }

static void render(void)
{
    int i = 0, x, y, r;
    top = DY; left = DX; colm = 0; inv = 0; endRow = 0;
    memset(scr, 0x55, sizeof(scr));   /* junk until FF */
    while (i < sl) {
        unsigned char c = sbuf[i++];
        if (c == 0x9b) {
            int v = -1;
            while (sbuf[i] >= '0' && sbuf[i] <= '9') v = (v < 0 ? 0 : v * 10) + sbuf[i++] - '0';
            if (sbuf[i] == ' ') { i++; assert(sbuf[i] == 'p'); i++; continue; }
            switch (sbuf[i++]) {
            case 'y': top = v < 0 ? DY : v; break;
            case 'x': left = v < 0 ? DX : v; break;
            case 'm': assert(v == 0 || v == 7); inv = v == 7; break;
            case 'C': colm += v < 0 ? 1 : v; break;
            case 'H': colm = 0; endRow = v; break;
            case 'K': assert(!inv); for (y = top; y < top + 8; y++) for (x = left + colm * 8; x < SW; x++) scr[y][x] = 0; break;
            default: assert(!"unknown CSI");
            }
        } else if (c == '\r') colm = 0;
        else if (c == 12) { memset(scr, 0, sizeof(scr)); colm = 0; }
        else {
            assert(c >= 32 && c <= HI && !(c >= 127 && c < 160));
            for (r = 0; r < 8; r++)
                for (x = 0; x < 8; x++) {
                    assert(left + colm * 8 + x < SW && top + r < SH);
                    scr[top + r][left + colm * 8 + x] = (unsigned char)((((fdata[r][c - LO] << x) & 0x80) != 0) ^ inv);
                }
            colm++;
        }
    }
}

static int check(struct Pic *p, struct PicFont *pf)
{
    int x, y, bad = 0;
    sl = 0;
    picStream(p, pf, DX, DY, sput);
    render();
    for (y = 0; y < SH; y++)
        for (x = 0; x < SW; x++) {
            int px = (x - DX) >> 1, py = y - DY, want = 0;
            if (x >= DX && py >= 0 && px < p->w && py < p->h) want = (p->mask[py * p->bpr + (px >> 3)] >> (7 - (px & 7))) & 1;
            if (y < DY + p->h + 8 && x >= DX && scr[y][x] != want) bad++;
        }
    assert(endRow >= 1 && DY + (endRow - 1) * 8 >= DY + p->h);
    return bad;
}

/* the stream before (picStreamOld) and now must leave the same screen; returns new bytes, prints both counts */
static unsigned char oldscr[SH][SW];
static int esc(int *offs) { int i, n = 0; *offs = 0; for (i = 0; i < sl; i++) if (sbuf[i] == 0x9b) { int j = i + 1; n++; while (sbuf[j] >= '0' && sbuf[j] <= '9') j++; if (sbuf[j] == 'x' || sbuf[j] == 'y') ++*offs; } return n; }
static void same(const char *name, struct Pic *p, struct PicFont *pf)
{
    int ob, oe, oo, ne, no;
    sl = 0; picStreamOld(p, pf, DX, DY, sput); render(); memcpy(oldscr, scr, sizeof(scr)); ob = sl; oe = esc(&oo);
    sl = 0; picStream(p, pf, DX, DY, sput); render(); ne = esc(&no);
    printf("%s: old %d bytes %d escapes (%d offset), new %d bytes %d escapes (%d offset)\n", name, ob, oe, oo, sl, ne, no);
    { int i, h[128] = {0}; for (i = 0; i < sl; i++) if (sbuf[i] == 0x9b) { int j = i + 1; while (sbuf[j] >= '0' && sbuf[j] <= '9') j++; h[sbuf[j] & 127]++; } if (getenv("PICHIST")) for (i = 0; i < 128; i++) if (h[i]) printf("  CSI %c: %d\n", i, h[i]); }
    assert(!memcmp(oldscr, scr, sizeof(scr)));
    assert(sl < ob && ne < oe);
    { int i, crs = 0; for (i = 0; i < sl; i++) crs += sbuf[i] == '\r';   /* CR only after an offset change or per row */
      printf("  %d CR\n", crs); assert(crs <= no + p->h + 2); }
}

/* tools/m3pic.py bit(): the rig's PLAIN test picture, 199x40 */
/* chunk into xch: tag, declared length, then the bytes given (the declared length may lie) */
static void xchunk(const char *t, int declared, const unsigned char *d, int n)
{
    int save = il; unsigned char tmp[1024];
    memcpy(tmp, ilbm, sizeof(tmp)); il = 0;
    tag(t); b32(declared); memcpy(ilbm + il, d, n); il += n; if (n & 1) b8(0);
    memcpy(xch, ilbm, il); xl = il;
    memcpy(ilbm, tmp, sizeof(tmp)); il = save;
}
static void formSize(void) { int x = il - 8; ilbm[4] = (unsigned char)(x >> 24); ilbm[5] = (unsigned char)(x >> 16); ilbm[6] = (unsigned char)(x >> 8); ilbm[7] = (unsigned char)x; }
static int put16(unsigned char *d, int o, int v) { d[o] = (unsigned char)(v >> 8); d[o + 1] = (unsigned char)v; return o + 2; }
static int put32(unsigned char *d, int o, unsigned v) { o = put16(d, o, (int)(v >> 16)); return put16(d, o, (int)(v & 0xffff)); }
/* PCHG as tools/picture_convert.py writes it: 6 lines, pens 1..3, line 0 sets pen 1, line 3 sets pens 2 and 3 */
static int pchgFix(unsigned char *d, int total, int extra)
{
    int o = 0;
    o = put16(d, o, 0); o = put16(d, o, 1); o = put16(d, o, 0); o = put16(d, o, 6);
    o = put16(d, o, 1); o = put16(d, o, 3); o = put16(d, o, 2); o = put32(d, o, (unsigned)total);
    o = put32(d, o, 0x90000000u);
    d[o++] = 1; d[o++] = 0; o = put16(d, o, 0x1a00);
    d[o++] = 2; d[o++] = 0; o = put16(d, o, 0x20b0); o = put16(d, o, 0x300c);
    while (extra--) d[o++] = 0;
    return o;
}
/* STPC as tools/picture_convert.py writes it: 32x4, 4 slots of 8 pixels, word (y * 16 + slot) * 0x101 & 0xfff */
static int stpcFix(unsigned char *d, int slots, int sw, int topword)
{
    int o = 0, y, k;
    o = put16(d, o, 1); o = put16(d, o, 1); o = put16(d, o, 0); o = put16(d, o, 4);
    o = put16(d, o, slots); o = put16(d, o, sw); o = put16(d, o, 1); o = put16(d, o, 0);
    for (y = 0; y < 4; y++) for (k = 0; k < slots; k++) o = put16(d, o, y == 3 && k == 0 && topword ? 0x1000 : ((y * 16 + k) * 0x101) & 0xfff);
    return o;
}
/* STPC version 2 (method C) for 4 rows: run pens' words then slots strip words per row, value (y * 16 + k) * 0x101 */
static int stpc2Fix(unsigned char *d, int slots, int sw, int run, int cyc)
{
    int o = 0, y, k, cw = slots + (run & 1) + (run >> 1 & 1) + (run >> 2 & 1) + (run >> 3 & 1);
    o = put16(d, o, 2); o = put16(d, o, 1); o = put16(d, o, 0); o = put16(d, o, 4);
    o = put16(d, o, slots); o = put16(d, o, sw); o = put16(d, o, run); o = put16(d, o, cyc);
    for (y = 0; y < 4; y++) for (k = 0; k < cw; k++) o = put16(d, o, ((y * 16 + k) * 0x101) & 0xfff);
    return o;
}
/* header pass, then the full pass with a colour table and planes; returns the header pass's colour error */
static const char *colourParse(struct Pic *p, unsigned char *mask, unsigned short *tab, unsigned char *pl)
{
    const char *e;
    memset(tab, 0xee, 4096); memset(pl, 0, 4096);
    assert(!picParse(ilbm, il, p, NULL, 0));
    assert(!p->pl && !p->ctab);
    e = p->cerr;
    memset(mask, 0, 65536);
    p->ctab = p->ckind ? tab : NULL; p->pl = p->depth == 2 ? pl : NULL;
    assert(!picParse(ilbm, il, p, mask, 0));
    return e;
}

static int m3bit(int x, int y)
{
    if (x == 0 || x == 198 || y == 0 || y == 39) return 1;
    return ((x / 3 + y / 2) % 3 == 0) || ((x * 7 + y * 5) % 13 < 3) || (x > 60 && x < 90 && y > 10 && y < 30);
}

/* the topaz 8 TextFont of a Kickstart ROM file into s (as tools/m3export3x.py topaz8; the ROM is never stored here) */
static unsigned char rom[1 << 19];
static int topazShapes(struct PicShapes *s, const char *path)
{
    static UWORD loc[512];
    FILE *f = fopen(path, "rb");
    long n, i, m, t;
    ULONG base, name = 0;
    if (!f) return 0;
    n = (long)fread(rom, 1, sizeof(rom), f); fclose(f);
    base = 0x1000000 - (ULONG)n;
    for (i = 0; i + 11 <= n && !name; i++) if (!memcmp(rom + i, "topaz.font", 11)) name = base + (ULONG)i;
    for (m = 10; name && m + 4 <= n; m += 2) {
        UWORD lo, hi, c;
        t = m - 10;   /* ln_Name sits at offset 10 of the TextFont */
        if (be32(rom + m) != name || be16(rom + t + 20) != 8 || be16(rom + t + 24) != 8) continue;
        lo = rom[t + 32]; hi = rom[t + 33];
        for (c = lo; c <= hi; c++) {
            loc[2 * (c - lo)] = be16(rom + be32(rom + t + 40) - base + 4 * (c - lo));
            loc[2 * (c - lo) + 1] = be16(rom + be32(rom + t + 40) - base + 4 * (c - lo) + 2);
        }
        return picShapes(s, rom + be32(rom + t + 34) - base, be16(rom + t + 38), loc, lo, hi, 8, 8);
    }
    return 0;
}

/* W220 file mock for picLoad: counts the bytes read (a seek past a chunk reads none of it) */
static unsigned char *mkFile; static long mkSize, mkPos, *mkRd, *mkMem;
static LONG mkRead(void *c, UBYTE *d, LONG n) { (void)c; if (mkPos + n > mkSize) n = mkSize - mkPos; memcpy(d, mkFile + mkPos, n); mkPos += n; *mkRd += n; return n; }
static LONG mkSeek(void *c, LONG p) { (void)c; mkPos = p; return 1; }
static UBYTE *mkAlloc(LONG n) { *mkMem += n; return malloc(n); }
static void mkFree(UBYTE *f, LONG n) { (void)n; free(f); }

int main(void)
{
    /* W250b: picture pens on a screen without mid-line copper: never 0..3, never the text pens' group */
    assert(picGroup(16, 9, 11) == 12);
    assert(picGroup(16, 13, 1) == 8);
    assert(picGroup(16, 13, 9) == 4);
    assert(picGroup(8, 1, 0) == 4);
    assert(picGroup(8, 5, 0) == 0);
    assert(picGroup(64, 1, 0) == 12);
    assert(picGroup(4, 1, 0) == 0);
    /* W254: the rainbow coloured the window frame on an A500 16-colour Shell: its text pen is never a frame pen */
    { static const UWORD dri[] = { 0, 1, 1, 2, 1, 3, 1, 0, 2 }, five[] = { 0, 1, 5 };
      assert(rbAlt(1, 4, dri, 9) == 5); assert(rbAlt(3, 3, dri, 9) == 7);
      assert(rbAlt(1, 4, five, 3) == 0); assert(rbAlt(1, 2, dri, 9) == 0); assert(rbAlt(4, 4, dri, 9) == 0); assert(rbAlt(-1, 4, dri, 9) == 0); }

    struct Pic p;
    struct PicFont pf, sp;
    static unsigned char mask[65536];
    int x, y, comp, bad, used = 0, k;
    font();
    picTable(&pf, &fdata[0][0], NC, floc, LO, HI, 8, 8);
    assert(pf.ch[0] == ' ' && !(pf.inv & 1) && pf.ch[15] && !pf.ch[5] && !pf.ch[10]);
    assert(pf.ch[1] == 'A' + 1 && !(pf.inv & 2) && pf.ch[14] && pf.ch[3] == 'A' + 3);
    picTable(&sp, NULL, 0, NULL, 1, 0, 8, 7);   /* not 8 wide: spaces method only */
    for (k = 0; k < 16; k++) assert(!sp.ch[k]);
    sp.cw = 8;
    for (comp = 0; comp < 2; comp++) {
        build(comp ? 157 : 64, comp ? 90 : 40, comp ? 2 : 1, comp, comp);
        assert(picIsIlbm(ilbm, il) && !picIsIlbm(ilbm + 1, il - 1));
        assert(!picParse(ilbm, il, &p, NULL, 0) && p.w == W && p.h == H && p.bpr == ((W + 15) / 16) * 2);
        assert(p.ckind == PIC_CNONE && !p.cerr && !p.cts && p.depth == (comp ? 2 : 1));   /* no colour chunk: as before */
        memset(mask, 0, sizeof(mask));
        assert(!picParse(ilbm, il, &p, mask, 0));
        for (y = 0; y < H; y++)
            for (x = 0; x < p.bpr * 8; x++)
                assert(((mask[y * p.bpr + (x >> 3)] >> (7 - (x & 7))) & 1) == (x < W && col(x, y) & (comp ? 3 : 1) ? 1 : 0));
        assert(picParse(ilbm, il - 40, &p, mask, 0) != NULL);   /* short BODY */
        bad = check(&p, &pf);
        printf("glyph table %dx%d comp %d: %d bytes, %d bad pixels\n", W, H, comp, sl, bad);
        assert(!bad);
        for (k = 0; k < sl; k++) if (sbuf[k] == 'A' + 3) used = 1;
        bad = check(&p, &sp);
        printf("spaces only %dx%d comp %d: %d bytes, %d bad pixels\n", W, H, comp, sl, bad);
        assert(!bad);
    }
    assert(used);
    p.w = 199; p.h = 40; p.bpr = 26; p.mask = mask;
    memset(mask, 0, sizeof(mask));
    for (y = 0; y < 40; y++) for (x = 0; x < 199; x++) if (m3bit(x, y)) mask[y * 26 + (x >> 3)] |= (unsigned char)(0x80 >> (x & 7));
    assert(!check(&p, &sp) && !check(&p, &pf));
    same("m3pic spaces only", &p, &sp);
    same("m3pic glyph table", &p, &pf);
    for (k = 0; k < 64; k++) {   /* random rows, dense and sparse: same screen as the old stream */
        static unsigned seed = 12345;
        int d = 1 + (k & 7);
        p.w = (unsigned short)(17 + (k * 37) % 300); p.h = (unsigned short)(1 + k % 23); p.bpr = (unsigned short)((p.w + 15) / 16 * 2);
        memset(mask, 0, sizeof(mask));
        for (y = 0; y < p.h; y++) for (x = 0; x < p.w; x++) { seed = seed * 1103515245u + 12345u; if ((seed >> 16) % 9 < (unsigned)d) mask[y * p.bpr + (x >> 3)] |= (unsigned char)(0x80 >> (x & 7)); }
        assert(!check(&p, &sp) && !check(&p, &pf));
        sl = 0; picStreamOld(&p, &sp, DX, DY, sput); render(); memcpy(oldscr, scr, sizeof(scr));
        sl = 0; picStream(&p, &sp, DX, DY, sput); render(); assert(!memcmp(oldscr, scr, sizeof(scr)));
    }
    {   /* colour chunks (P4) */
        static unsigned short tab[2048];
        static unsigned char pl[4096], d[1024];
        const char *e;
        int n;
        n = pchgFix(d, 3, 0); xchunk("PCHG", n, d, n); cmap4 = 1;
        build(40, 6, 2, 1, 0);
        e = colourParse(&p, mask, tab, pl);
        assert(!e && p.ckind == PIC_CPCHG && p.cw == 3 && p.cts == 6 * 3 * 2 && p.nbase == 4);
        assert(p.base[1] == 0x123 && p.base[2] == 0x456 && p.base[3] == 0x789);
        for (y = 0; y < 6; y++) {
            assert(tab[y * 3] == 0xa00);
            assert(tab[y * 3 + 1] == (y < 3 ? 0x456 : 0x0b0) && tab[y * 3 + 2] == (y < 3 ? 0x789 : 0x00c));
        }
        for (y = 0; y < 6; y++)   /* both planes kept, pad bits clear */
            for (x = 0; x < p.bpr * 8; x++) {
                int c = x < W ? col(x, y) : 0, o = y * p.bpr + (x >> 3), b = 7 - (x & 7);
                assert(((pl[o] >> b) & 1) == (c & 1) && ((pl[p.bpr * 6 + o] >> b) & 1) == ((c >> 1) & 1));
                assert(((mask[o] >> b) & 1) == (c ? 1 : 0));
            }
        puts("PCHG 40x6 2 planes: table and planes ok");
        n = pchgFix(d, 3, 0); xchunk("PCHG", n, d, n); cmap4 = 0;   /* 2-pen CMAP: no base for pens 2 and 3 */
        build(40, 6, 2, 1, 0);
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE && !p.cts);
        cmap4 = 1;
        n = pchgFix(d, 4, 0); xchunk("PCHG", n, d, n); build(40, 6, 2, 1, 0);   /* change count lies */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = pchgFix(d, 3, 2); xchunk("PCHG", n, d, n); build(40, 6, 2, 1, 0);   /* oversized: junk after the lists */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = pchgFix(d, 3, 0); xchunk("PCHG", n - 2, d, n - 2); build(40, 6, 2, 1, 0);   /* undersized: list runs out */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = pchgFix(d, 3, 0); d[28] = 0x4b; xchunk("PCHG", n, d, n); build(40, 6, 2, 1, 0);   /* pen 4 */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = pchgFix(d, 3, 0); xchunk("PCHG", n, d, n); xpost = 1; build(40, 6, 2, 1, 0);
        il -= 6; formSize();   /* cut by the file end: refused, picture still parses */
        e = colourParse(&p, mask, tab, pl);
        assert(e && !strcmp(e, "colour chunk runs past the file end") && p.ckind == PIC_CNONE && !p.cts);
        xpost = 0;
        n = pchgFix(d, 3, 0); xchunk("PCHG", 0x7ffffff0, d, n); build(40, 6, 2, 1, 0);   /* huge length, mid file */
        assert(picParse(ilbm, il, &p, NULL, 0) && p.ckind == PIC_CNONE);   /* swallows BODY: refused whole */
        puts("PCHG refusals ok");
        n = stpcFix(d, 4, 8, 0); xchunk("STPC", n, d, n); cmap4 = 0;
        build(32, 4, 1, 0, 0);
        e = colourParse(&p, mask, tab, pl);
        assert(!e && p.ckind == PIC_CSTPC && p.cw == 4 && p.sw == 8 && p.cts == 4 * 4 * 2 && !p.pl);
        for (y = 0; y < 4; y++) for (k = 0; k < 4; k++) assert(tab[y * 4 + k] == (((y * 16 + k) * 0x101) & 0xfff));
        assert(tab[16] == 0xeeee);   /* nothing written past the table */
        puts("STPC 32x4 1 plane: table ok");
        n = stpcFix(d, 4, 7, 0); xchunk("STPC", n, d, n); build(32, 4, 1, 0, 0);   /* strips miss the width */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = stpcFix(d, 4, 8, 1); xchunk("STPC", n, d, n); build(32, 4, 1, 0, 0);   /* word above 12 bits */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = stpcFix(d, 4, 8, 0); xchunk("STPC", n + 2, d, n + 2); build(32, 4, 1, 0, 0);   /* oversized */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = stpcFix(d, 4, 8, 0); xchunk("STPC", n, d, n); build(32, 4, 2, 0, 0);   /* STPC on 2 planes */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = stpcFix(d, 4, 8, 0); xchunk("STPC", n, d, n); xpost = 1; build(32, 4, 1, 0, 0);
        il -= 10; formSize();
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        xpost = 0; xl = 0;
        puts("STPC refusals ok");
        n = stpc2Fix(d, 4, 8, 7, 0x31); xchunk("STPC", n, d, n); build(32, 4, 2, 0, 0);   /* method C1 */
        e = colourParse(&p, mask, tab, pl);
        assert(!e && p.ckind == PIC_CLINE && p.cw == 7 && p.sw == 8 && p.crun == 7 && p.ccyc == 0x31 && p.cts == 4 * 7 * 2);
        for (y = 0; y < 4; y++) for (k = 0; k < 7; k++) assert(tab[y * 7 + k] == (((y * 16 + k) * 0x101) & 0xfff));
        assert(tab[28] == 0xeeee);
        n = stpc2Fix(d, 4, 8, 11, 0x322); xchunk("STPC", n, d, n); build(32, 4, 2, 0, 0);   /* method C2 */
        assert(!colourParse(&p, mask, tab, pl) && p.ckind == PIC_CLINE && p.cw == 7 && p.crun == 11 && p.ccyc == 0x322);
        puts("STPC version 2 32x4 2 planes: C1 and C2 tables ok");
        n = stpc2Fix(d, 4, 8, 7, 0x31); xchunk("STPC", n, d, n); build(32, 4, 1, 0, 0);   /* version 2 on 1 plane */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = stpc2Fix(d, 4, 8, 7, 0x21); xchunk("STPC", n, d, n); build(32, 4, 2, 0, 0);   /* pen 3 never set */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = stpc2Fix(d, 4, 8, 15, 0x31); xchunk("STPC", n, d, n); build(32, 4, 2, 0, 0);   /* strip pen also in the run */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = stpc2Fix(d, 4, 8, 7, 0x431); xchunk("STPC", n, d, n); build(32, 4, 2, 0, 0);   /* bits past the cycle */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        n = stpc2Fix(d, 4, 8, 7, 0x31); xchunk("STPC", n - 2, d, n - 2); build(32, 4, 2, 0, 0);   /* short */
        assert(colourParse(&p, mask, tab, pl) && p.ckind == PIC_CNONE);
        xl = 0;
        puts("STPC version 2 refusals ok");
        {   /* W218: STPS (the deep picture: 8 planes, 3 colours, raw rows) beside STPC v2; deep=1 takes STPS, else the
               copper picture stays. A wrong STPS length is skipped */
            unsigned char sd[200], both[1024];
            int bl, sn = 0, x, cut;
            const char *e2;
            n = stpc2Fix(d, 4, 8, 7, 0x31); xchunk("STPC", n, d, n); memcpy(both, xch, xl); bl = xl;
            sn = put16(sd, sn, 1); sn = put16(sd, sn, 8); sn = put16(sd, sn, 3); sn = put16(sd, sn, 0);
            for (k = 0; k < 9; k++) sd[sn++] = (unsigned char)(k * 28);
            sd[sn++] = 0;   /* palette pad */
            for (y = 0; y < 4; y++) for (k = 0; k < 8; k++) for (x = 0; x < 4; x++) sd[sn++] = (unsigned char)(k < 2 ? 0x5a ^ y : 0);
            for (cut = 0; cut < 2; cut++) {
                xchunk("STPS", sn - cut * 2, sd, sn - cut * 2); memcpy(both + bl, xch, xl); memcpy(xch, both, bl + xl); xl += bl;
                build(32, 4, 2, 0, 0);
                e2 = colourParse(&p, mask, tab, pl);
                assert(!e2 && p.ckind == PIC_CLINE && p.depth == 2);   /* deep=0: the copper picture */
                assert(!picParse(ilbm, il, &p, NULL, 1));
                if (cut) { assert(p.depth == 2 && p.ckind == PIC_CLINE && p.ncm == 2); continue; }   /* bad STPS: skipped */
                assert(p.depth == 8 && p.ckind == PIC_CNONE && p.ncm == 3 && !p.comp && !p.mplane && p.blen == 4 * 8 * 4);
                assert(p.cm[1] == 28 && p.cm[3] == 84 && p.body[0] == 0x5a && p.body[4] == 0x5a && p.body[8] == 0);
                memset(mask, 0, 65536);
                assert(!picParse(ilbm, il, &p, mask, 1) && p.depth == 8 && p.ckind == PIC_CNONE);
            {   /* W220: picLoad seeks past STPS on a shallow screen (never read, smaller buffer), keeps it when deep */
                static unsigned char fbuf[65536];
                static long rd, mem;
                struct PicIO io; long got = 0, stps = 0, q = 12;
                unsigned char *g;
                for (; q + 8 <= il; ) { long l = (ilbm[q+4] << 24 | ilbm[q+5] << 16 | ilbm[q+6] << 8 | ilbm[q+7]); if (!memcmp(ilbm + q, "STPS", 4)) stps = 8 + l + (l & 1); q += 8 + l + (l & 1); }
                assert(stps > 0);
                memcpy(fbuf, ilbm, il);
                io.ctx = NULL; io.read = mkRead; io.seek = mkSeek; io.alloc = mkAlloc; io.free = mkFree;
                mkFile = fbuf; mkSize = il; mkRd = &rd;
                rd = 0; mkMem = &mem; mem = 0;
                g = picLoad(&io, il, 0, &got);
                assert(g && got == il - stps && rd < il - stps + 9 * 8 && mem == il - stps && !memmem(g, got, "STPS", 4));
                assert(!picParse(g, got, &p, NULL, 1) && p.depth == 2 && p.ckind == PIC_CLINE);   /* as before, STPS or not */
                free(g);
                rd = 0;
                g = picLoad(&io, il, 1, &got);
                assert(g && got == il && rd == il && !memcmp(g, ilbm, il));
                assert(!picParse(g, got, &p, NULL, 1) && p.depth == 8);
                free(g);
            }
            }
            xl = 0;
            puts("STPS deep picture: picked on deep, skipped otherwise and when its length is wrong ok");
        }
    }
    {   /* Kickstart 1.3 stream bytes as before the 2.x+ glyph export (FNV-1a of the m3pic stream) */
        static const unsigned want[2][2] = { { 19455, 0x2d882e8eu }, { 19496, 0xc7d553afu } };
        unsigned h;
        p.w = 199; p.h = 40; p.bpr = 26; p.mask = mask;
        memset(mask, 0, sizeof(mask));
        for (y = 0; y < 40; y++) for (x = 0; x < 199; x++) if (m3bit(x, y)) mask[y * 26 + (x >> 3)] |= (unsigned char)(0x80 >> (x & 7));
        for (k = 0; k < 2; k++) {
            sl = 0; picStream(&p, k ? &sp : &pf, DX, DY, sput);
            for (h = 2166136261u, x = 0; x < sl; x++) h = (h ^ sbuf[x]) * 16777619u;
            assert(sl == (int)want[k][0] && h == want[k][1]);
        }
        puts("1.3 stream bytes unchanged");
    }
    {   /* Kickstart 2.x+ glyph export */
        static struct PicShapes gs;
        static unsigned char ref[4096], qm[16];
        static const unsigned char two[] = { 0x9b, '0', ' ', 'p', 0x9b, '0', 'm', 12, 0x9b, '0', ';', '7', 'm', ' ', 0x9b, '0', 'm', '\n', 0x9b, ' ', 'p' };
        const char *rp = getenv("UPTERM_ROM") ? getenv("UPTERM_ROM") : "../UP-Term/roms/kick40068-a1200.rom";
        struct Pic q;
        FILE *f;
        int rl;
        assert(!picShapes(&gs, &fdata[0][0], NC, floc, LO, HI, 8, 7) && !picShapes(&gs, &fdata[0][0], NC, floc, LO, HI, 17, 8));
        assert(picShapes(&gs, &fdata[0][0], NC, floc, LO, HI, 8, 8) == NC - 33 && gs.ch[0] == ' ');   /* 127..159 left out */
        q.w = 8; q.h = 8; q.bpr = 2; q.mask = qm;   /* a solid cell, a blank one: inverse space, the blank dropped */
        for (y = 0; y < 8; y++) qm[2 * y] = 0xf0;
        sl = 0; picGlyphs(&q, &gs, sput);
        assert(sl == (int)sizeof(two) && !memcmp(sbuf, two, sizeof(two)));
        if (topazShapes(&gs, rp)) {   /* byte-equal to tools/m3export3x.py's glyph.txt for the same picture and ROM */
            sl = 0; picGlyphs(&p, &gs, sput);
            assert((f = fopen("tests/m3glyph.txt", "rb")));
            rl = (int)fread(ref, 1, sizeof(ref), f); fclose(f);
            for (x = 0; x < sl; x++) if (sbuf[x] == 0x9b) { for (y = x + 1; sbuf[y] < 0x40; ) y++;
                assert(sbuf[y] != 'x' && sbuf[y] != 'y'); }
            printf("m3pic glyph export: %d bytes, reference %d\n", sl, rl);
            assert(sl == rl && !memcmp(sbuf, ref, rl));
        } else printf("[INFO] no Kickstart ROM at %s: glyph export byte check skipped\n", rp);
    }
    puts("pictest: PASS");
    return 0;
}
