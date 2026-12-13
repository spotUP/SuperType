/* reveal.c -- REVEAL=<style>: many ways to bring a page of text onto the console.
 *
 * Works on the pages dotmatrix.c lays out (the same pager as PRINTER and FALLINGROWS, mode 7 there). Every glyph
 * gets a frame at which it settles (tm) and, for some styles, a run of frames before that in which its cell shows
 * random glyphs (jk) or the glyph falls down its column (RAIN). Each frame the cells that change are written with
 * cursor moves relative to the page start (CSI A/B/C, CR), so this needs only a console: a vtcon Shell, a CON window, any screen.
 * No bitplane, copper or sprite use: RASTERBARS, COPPERLETTERS and the rainbow pen run beside it untouched.
 *
 * When every glyph has settled (or wait() stops the show: Ctrl-C, Ctrl-D) the cursor returns to the page start and
 * the page's own bytes are written once more, unchanged and in order, over the same cells. That write is what the
 * console state ends on (cursor, pens, tabs, every escape), exactly as plain output.
 *
 * Colour and style escapes (SGR, "...m") inside the page are replayed for each glyph drawn out of order, so
 * coloured text keeps its colours while it appears.
 * shortcut: pens set before SuperType started are not known: a page that changes pens falls back to the stock
 * pens from there on (BLACK is known, supertype.c reports it through rvSeen). Read the ConUnit pens if seen.
 * shortcut: at most 15 pen changes a page and 48 bytes of them since the last reset are replayed; glyphs past that
 * appear in the stock pen until the page lands. Raise POOL/PLEN if a text needs more.
 * shortcut: escapes that move the cursor are not followed while the page appears (the landing write still obeys
 * them), as in dotmatrix.c.
 * shortcut: a window resized or scrolled by other output while a page appears shows that page misplaced until it
 * lands; add dotmatrix.c's gone() check here if seen.
 */
#ifndef RV_HOST
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#else
static unsigned short rvHostBlk[2048 * 2];   /* host test: tm, jk, at without AllocMem */
#define AllocMem(n, f) ((void *)rvHostBlk)
#define FreeMem(p, n)
#endif
#include "reveal.h"

extern WORD rnd(WORD n);   /* supertype.c: 0..n-1, repeatable with SEED */

enum { TYPE, FAST, TELETYPE, INSTANT, LINE, WORDS, DECODE, MATRIX, SCATTER, WIPE, CENTER, CURTAIN, RAIN, REVERSE,
       SPIRAL, DIAGONAL, BLINDS, RISE, NSTYLE };
static const char *const names[NSTYLE] = { "TYPE", "FAST", "TELETYPE", "INSTANT", "LINE", "WORD", "DECODE", "MATRIX",
    "SCATTER", "WIPE", "CENTER", "CURTAIN", "RAIN", "REVERSE", "SPIRAL", "DIAGONAL", "BLINDS", "RISE" };
const char rvHelp[] =
    "REVEAL=<style>, how the text appears:\n"
    "  TYPE      a human typist with pauses and corrected typing errors (default)\n"
    "  FAST      typed at four characters a frame, no pauses\n"
    "  TELETYPE  a steady ten characters a second, like a 110 baud teletype\n"
    "  INSTANT   each page at once\n"
    "  LINE      one whole line after the other\n"
    "  WORD      one whole word after the other\n"
    "  DECODE    every character flickers through random glyphs, then settles, in reading order\n"
    "  MATRIX    random glyphs run down every column and settle into the text\n"
    "  SCATTER   the characters appear in random order\n"
    "  WIPE      a wipe from the left edge to the right over the whole page\n"
    "  CENTER    every line grows outwards from its middle\n"
    "  CURTAIN   the page closes in from both side edges to the middle\n"
    "  RAIN      the characters fall from the top of the page down to their places\n"
    "  REVERSE   typed backwards, from the last character to the first\n"
    "  SPIRAL    a spiral from the page corner inwards to the middle\n"
    "  DIAGONAL  a slanted wipe from the top left corner\n"
    "  BLINDS    odd lines fill from the left, even lines from the right\n"
    "  RISE      line by line from the bottom of the page upwards\n"
    "chipset styles (planar screen; the page lands hidden, then the hardware shows it):\n"
    "  FADE      the copper fades the text in from the background colour, top lines first\n"
    "  SCANLINE  a white raster line runs down the page and leaves the text behind it\n"
    "  VENETIAN  every text row opens scanline by scanline like a blind\n"
    "  WEAVE     the even scanlines run down the page, then the odd ones run back up\n"
    "  SHUTTER   the page opens from its middle scanline outwards\n"
    "  BEAM      a copper wipe from the left edge to the right, in steps of the copper's 4 pixels\n"
    "  SLASH     a slanted copper wipe, every scanline a little later than the one above\n"
    "  ZIGZAG    a copper wipe from the left on even rows and from the right on odd rows\n"
    "  SLIDE     the blitter slides the rows in, from the right and the left in turn\n"
    "  TILES     the blitter puts the page down tile by tile in random order\n";
static const char *const chips[] = { "FADE", "SCANLINE", "VENETIAN", "WEAVE", "SHUTTER", "BEAM", "SLASH",
    "ZIGZAG", "SLIDE", "TILES" };
#define NCHIP ((WORD)(sizeof(chips) / sizeof(chips[0])))
WORD rvStyle;

WORD rvFind(const UBYTE *s)
{
    WORD k;
    for (k = 0; k < NSTYLE + NCHIP; k++) {
        const char *c = k < NSTYLE ? names[k] : chips[k - NSTYLE];
        const UBYTE *q = s;
        for (; *c && (*q & 0xdf) == (UBYTE)*c; q++, c++) ;
        if (!*c && !*q) return k < NSTYLE ? k : (WORD)(RV_CHIP + k - NSTYLE);
    }
    return -1;
}

static WORD clamp(WORD v) { return v < 0 ? 0 : v > 256 ? 256 : v; }

/* sp: scanlines a frame, so a tall page takes about as long as a short one */
WORD rvChip(WORD k, WORD f, WORD y, WORD yr, WORD row, WORD H, WORD *x)
{
    WORD sp = 2 + (H >> 6), d;
    *x = 256;
    switch (k) {
    case 0: return clamp(f * 16 - y * 2);                                              /* FADE */
    case 1: d = f * sp - y; return d <= 0 ? 0 : d <= 3 ? 257 : 256;                     /* SCANLINE */
    case 2: d = (f >> 1) - yr; return d <= 0 ? 0 : d == 1 ? 257 : 256;                  /* VENETIAN */
    case 3: d = (y & 1) ? f * sp - H - (H - 1 - y) : f * sp - y; return clamp(d << 2);   /* WEAVE: each line ramps in over 64 */
    case 4:                                                                             /* SHUTTER */
        d = y - (H >> 1); if (d < 0) d = -d - 1;
        d = ((f * sp) >> 1) - d; return d <= 0 ? 0 : d <= 2 ? 257 : 256;
    case 5: *x = clamp(f * 8); return 256;                                              /* BEAM */
    case 6: *x = clamp(f * 8 - (y >> 1)); return 256;                                   /* SLASH */
    default: *x = clamp(f * 8); if (row & 1) *x = -*x; return 256;                      /* ZIGZAG */
    }
}

/* a / b by subtraction: no divide routine in this link (-nostdlib) */
static WORD quot(WORD a, WORD b) { WORD q = 0; for (; a >= b; a -= b) q++; return q; }

WORD rvChipFrames(WORD k, WORD H, WORD ry)
{
    WORD sp = 2 + (H >> 6);
    switch (k) {
    case 0: return (H >> 3) + 17;
    case 1: return quot(H, sp) + 5;
    case 2: return 2 * ry + 4;
    case 3: return quot(2 * H + 64, sp) + 2;   /* + the last line's 64-step ramp */
    case 4: return quot(H, sp) + 6;
    case 6: return 33 + (H >> 4);
    default: return 32;
    }
}

#define RV_MAX 2048   /* dotmatrix.c's page size */
#define DONE 0xffff
#define POOL 16
#define PLEN 48
#define STRUCK 0xfe     /* a glyph that a later one overstrikes (backspace, return): never drawn */
#define PLAINPEN 0xff   /* a pen state that did not fit the pool */
/* tm, jk, at: one block of 4 x page length AllocMem'd per rvRun and freed before it lands the page (not BSS: 8 KB
   taken by every SuperType run); rvRun is the only reader */
static UWORD *tm;   /* frame the glyph settles; DONE once drawn */
static UBYTE *jk;   /* frames before that with random glyphs in its cell; RAIN: rows it falls */
static UBYTE *at;   /* its pen state, an index into pool */
static UBYTE pool[POOL][PLEN], plen[POOL];   /* pen states of this page; 0 = at the page start */
static UBYTE cur[PLEN], sq[PLEN];            /* pen escapes since the last reset; the escape being read */
static WORD curLen, sqn, inEsc;              /* kept from page to page */
static UBYTE ob[256];
static WORD on, cr, cc, ca, xMax;
static void (*sayf)(const char *, LONG);

static void flush(void) { if (on) sayf((const char *)ob, on); on = 0; }
static void emit(UBYTE c) { if (on == (WORD)sizeof(ob)) flush(); ob[on++] = c; }
static void num(WORD n)   /* decimal below 1000 without a divide (no C library) */
{
    static const WORD p10[] = { 100, 10, 1 };
    WORD d, k, lead = 0;
    for (k = 0; k < 3; k++) {
        for (d = 0; n >= p10[k]; d++) n -= p10[k];
        if (d || lead || k == 2) { emit((UBYTE)('0' + d)); lead = 1; }
    }
}
/* moves relative to the page start, never CSI row;col H: under vtcon the ConUnit's cu_YCP stays 0, so an absolute
   row put every page on the window's top rows (rig 33 AGA, 2026-12-05) */
static void go(WORD r, WORD c)
{
    if (r != cr) { emit(0x9b); num(r < cr ? cr - r : r - cr); emit(r < cr ? 'A' : 'B'); }
    if (c != cc) { emit('\r'); if (c) { emit(0x9b); num(c); emit('C'); } }
    cr = r; cc = c;
}
static void setPen(WORD a)
{
    WORD i;
    emit(0x9b); emit('0'); emit('m');
    if (a != PLAINPEN) for (i = 0; i < plen[a]; i++) emit(pool[a][i]);
    ca = a;
}
/* glyph g in pen state a on page cell r, c. Never the last column: a console that wraps at once there would put
   the cursor where the relative moves do not expect it (and scroll the page on the bottom row); the landing write
   fills it.
   shortcut: the last column appears only at the landing; track the wrap per console if a full-width page is seen */
static void cell(WORD r, WORD c, UBYTE g, WORD a)
{
    if (c >= xMax) return;
    if (r != cr || c != cc) go(r, c);
    if (a != ca) setPen(a);
    emit(g);
    cc = c + 1;
}

/* one byte of the page through the escape reader; returns 1 when it ended a pen escape (cur changed) */
static WORD pen(UBYTE c);
void rvSeen(const char *s) { while (*s) pen((UBYTE)*s++); }
static WORD pen(UBYTE c)
{
    WORD i, p;
    if (!inEsc) { if (c == 0x1b || c == 0x9b) { inEsc = 1; sq[0] = c; sqn = 1; } return 0; }
    if (sqn < PLEN) sq[sqn++] = c; else sqn = PLEN + 1;   /* too long to replay */
    if (!(c >= 0x40 && c <= 0x7e && c != '[')) return 0;
    inEsc = 0;
    if (c != 'm') return 0;
    p = sq[0] == 0x9b ? 1 : 2;
    if (sqn <= PLEN && (sqn == p + 1 || (sqn == p + 2 && sq[p] == '0'))) { curLen = 0; return 1; }   /* reset */
    if (sqn > PLEN || curLen + sqn > PLEN) { curLen = PLEN + 1; return 1; }   /* unknown until the next reset */
    for (i = 0; i < sqn; i++) cur[curLen++] = sq[i];
    return 1;
}

void rvRun(const UBYTE *page, const UWORD *pos, WORD len, WORD c0, WORD R, WORD xmax,
           void (*say)(const char *, LONG), WORD (*wait)(WORD), void (*land)(void))
{
    static WORD lo[64], hi[64];
    static UWORD cb[256];
    WORD i, k = 0, n = 0, w = 0, a = 0, np = 1, maxc = 0, back = 0, f, next, stop = 0, r, c, sp = 1, st = rvStyle;
    sayf = say; on = 0; cr = 0; cc = c0; ca = 0;   /* the cursor is on the page start, in its pen */
    xMax = xmax;
    if (len > RV_MAX) len = 0;   /* not a dotmatrix.c page: land it only */
    if (len && !(tm = AllocMem(4L * len, MEMF_PUBLIC))) len = 0;   /* no memory: land it only */
    jk = (UBYTE *)(tm + len); at = jk + len;
    for (i = 0; i < 64; i++) { lo[i] = 255; hi[i] = 0; }
    plen[0] = 0;
    if (curLen <= PLEN) for (i = 0; i < curLen; i++) pool[0][plen[0]++] = cur[i];
    for (i = 0; i < len; i++) {   /* pass 1: pen state of every glyph, the page's extent */
        if (pos[i] == 0xffff) {
            if (page[i] == '\b' || page[i] == '\r') back = 1;
            if (pen(page[i])) {
                if (np < POOL && curLen <= PLEN) { for (k = 0; k < curLen; k++) pool[np][k] = cur[k]; plen[np] = (UBYTE)curLen; a = np++; }
                else a = PLAINPEN;
            }
            continue;
        }
        at[i] = (UBYTE)a; n++;
        r = (pos[i] >> 8) & 63; c = pos[i] & 255;
        if (c < lo[r]) lo[r] = c;
        if (c > hi[r]) hi[r] = c;
        if (c > maxc) maxc = c;
    }
    if (back) for (i = 0; i < len; i++) {   /* rows only grow along the page: look to the end of the glyph's row */
        if (pos[i] == 0xffff) continue;
        for (k = i + 1; k < len && (pos[k] == 0xffff || (pos[k] >> 8) == (pos[i] >> 8)); k++)
            if (pos[k] == pos[i]) { at[i] = STRUCK; break; }
    }
    for (i = 0; i < 256; i++) cb[i] = (UWORD)(st == RAIN ? rnd(16) : rnd(32));
    /* pass 2: the frame every glyph settles. RAIN runs bottom up so that in a column the lower glyph starts first */
    for (k = 0, i = st == RAIN ? len - 1 : 0; i >= 0 && i < len; i += st == RAIN ? -1 : 1) {
        UWORD t = 0;
        UBYTE j = 0, g = page[i];
        if (pos[i] == 0xffff) { sp = 1; continue; }
        if (at[i] == STRUCK) { tm[i] = DONE; continue; }
        r = pos[i] >> 8; c = pos[i] & 255;
        if (g == ' ') sp = 1; else if (sp) { sp = 0; w++; }
        switch (st) {
        case FAST: t = (UWORD)(k >> 2); break;
        case TELETYPE: t = (UWORD)(5 * k); break;
        case LINE: t = (UWORD)(10 * r); break;
        case WORDS: t = (UWORD)(6 * w); break;
        case DECODE: t = (UWORD)(k >> 1); j = 8; break;
        case MATRIX: t = (UWORD)(cb[c] + 2 * r); j = 5; break;
        case SCATTER: t = (UWORD)rnd((WORD)((n >> 3) + 12)); break;
        case WIPE: t = (UWORD)(c >> 1); break;
        case CENTER: { WORD d = 2 * c - lo[r & 63] - hi[r & 63]; t = (UWORD)(((d < 0 ? -d : d) >> 1) + 3 * r); break; }
        case CURTAIN: t = (UWORD)(c < maxc - c ? c : maxc - c); break;
        case RAIN: {   /* falls from the page top; on the first row left of the page start is old text: from row 1 */
            WORD y0 = c < c0 ? 1 : 0;
            j = (UBYTE)(r > y0 ? r - y0 : 0);
            t = (UWORD)(cb[c] + j); cb[c] += 2;   /* a blank settles when it would land: the glyphs below it have passed */
            break; }
        case REVERSE: t = (UWORD)((n - 1 - k) >> 1); break;
        case SPIRAL: {
            WORD H = R, W = maxc + 1, L = r, h, ww, y, x;
            UWORD d;
            if (c < L) L = c;
            if (H - 1 - r < L) L = H - 1 - r;
            if (W - 1 - c < L) L = W - 1 - c;
            if (L < 0) L = 0;
            h = H - 2 * L; ww = W - 2 * L; y = r - L; x = c - L;
            d = (UWORD)((UWORD)(2 * L) * (UWORD)(H + W) - (UWORD)(4 * L) * (UWORD)L);
            if (y == 0) d += x;
            else if (x == ww - 1) d += ww - 1 + y;
            else if (y == h - 1) d += ww - 1 + h - 1 + (ww - 1 - x);
            else d += 2 * (ww - 1) + h - 1 + (h - 1 - y);
            t = d >> 4;
            break; }
        case DIAGONAL: t = (UWORD)((c + 4 * r) >> 1); break;
        case BLINDS: t = (UWORD)(((r & 1) ? maxc - c : c) >> 1); break;
        case RISE: t = (UWORD)(8 * (R - 1 - r)); break;
        default: break;   /* INSTANT */
        }
        if (g == ' ') j = 0;   /* blanks do not flicker */
        if (st != RAIN) t += j;
        tm[i] = t; jk[i] = j; k++;
    }
    for (f = 0; ; f = next) {
        next = 0x7fff;
        for (i = 0; i < len; i++) {
            WORD t, s;
            if (pos[i] == 0xffff || tm[i] == DONE) continue;
            t = (WORD)tm[i]; s = t - jk[i]; r = pos[i] >> 8; c = pos[i] & 255;
            if (f >= t) {
                /* a blank in the stock pen on a fresh row is already there */
                if (page[i] != ' ' || plen[at[i] == PLAINPEN ? 0 : at[i]] || at[i] == PLAINPEN) cell(r, c, page[i], at[i]);
                if (st == RAIN && jk[i]) cell(r - 1, c, ' ', 0);
                tm[i] = DONE;
            } else if (f >= s) {
                if (st == RAIN) {
                    WORD y = r - (t - f);
                    cell(y, c, page[i], at[i]);
                    if (f > s) cell(y - 1, c, ' ', 0);
                } else cell(r, c, (UBYTE)(33 + rnd(94)), at[i]);
                next = f + 1;
            } else if (s < next) next = s;
        }
        flush();
        if (next == 0x7fff) break;
        if (wait(next - f)) { stop = 1; break; }
    }
    if (stop && st == RAIN)   /* glyphs in flight are on cells that are not theirs: blank them */
        for (i = 0; i < len; i++)
            if (pos[i] != 0xffff && tm[i] != DONE && f >= (WORD)tm[i] - jk[i])
                cell((pos[i] >> 8) - ((WORD)tm[i] - f), pos[i] & 255, ' ', 0);
    go(0, c0);   /* the page start, in the pen the page starts in */
    if (ca) setPen(0);
    flush();
    if (len) FreeMem(tm, 4L * len);
    land();
}
