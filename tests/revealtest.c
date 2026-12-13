/* host self-check of reveal.c: on a small emulated console every REVEAL style, run to its end or stopped half way,
   leaves exactly the screen, pens and cursor that plain output leaves: make revealtest */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define DM_HOST
#define RV_HOST
typedef short WORD; typedef long LONG; typedef unsigned char UBYTE; typedef unsigned short UWORD;
#include "../dotmatrix.c"
static unsigned seed = 1;
WORD rnd(WORD n) { seed = seed * 1103515245u + 12345u; return (WORD)((seed >> 16) % (unsigned)n); }
#include "../reveal.c"

/* the console: W x H cells, wrap when a glyph arrives past the last column (as lay() models it), newline = first
   column of the next row and a scroll on the last row, tab stops every 8, CSI H / A / B / C, and the pen as the text
   of the pen escapes since the last reset */
#define W 20
#define H 8
struct con { UBYTE ch[H][W]; UBYTE at[H][W]; int r, c, esc, np, pen; char p[64]; char pens[40][64]; char cur[64]; };
static struct con scr, ref;
static struct con *tty;
static void scroll(struct con *t)
{
    memmove(t->ch[0], t->ch[1], (H - 1) * W); memset(t->ch[H - 1], ' ', W);
    memmove(t->at[0], t->at[1], (H - 1) * W); memset(t->at[H - 1], 0, W);
}
static int penId(struct con *t)
{
    int i;
    for (i = 0; i < t->np; i++) if (!strcmp(t->pens[i], t->cur)) return i;
    assert(t->np < 40); strcpy(t->pens[t->np], t->cur); return t->np++;
}
static void conPut(struct con *t, UBYTE c)
{
    if (t->esc) {
        size_t n = strlen(t->p);
        if (c >= 0x40 && c <= 0x7e && c != '[') {
            int a = 0, b = 0;
            sscanf(t->p, "%d;%d", &a, &b);
            t->esc = 0;
            if (c == 'H') { t->r = a < 1 ? 0 : a > H ? H - 1 : a - 1; t->c = b < 1 ? 0 : b > W ? W - 1 : b - 1; }
            else if (c == 'A') { t->r -= a ? a : 1; if (t->r < 0) t->r = 0; }
            else if (c == 'B') { t->r += a ? a : 1; if (t->r > H - 1) t->r = H - 1; }
            else if (c == 'C') { t->c += a ? a : 1; if (t->c > W - 1) t->c = W - 1; }
            else if (c == 'm') {
                if (!t->p[0] || !strcmp(t->p, "0")) t->cur[0] = 0;
                else { assert(strlen(t->cur) + n + 2 < sizeof(t->cur)); strcat(t->cur, t->p); strcat(t->cur, ";"); }
                t->pen = penId(t);
            }
        } else if (c != '[') { assert(n + 1 < sizeof(t->p)); t->p[n] = (char)c; t->p[n + 1] = 0; }
        return;
    }
    if (c == 0x1b || c == 0x9b) { t->esc = 1; t->p[0] = 0; }
    else if (c == '\n') { t->c = 0; if (t->r == H - 1) scroll(t); else t->r++; }
    else if (c == '\r') t->c = 0;
    else if (c == '\b') { if (t->c > 0) t->c--; }
    else if (c == '\t') { t->c = (t->c + 8) & ~7; if (t->c > W) t->c = W; }
    else if (c >= ' ' && c != 127) {
        if (t->c >= W) { t->c = 0; if (t->r == H - 1) scroll(t); else t->r++; }
        t->ch[t->r][t->c] = c; t->at[t->r][t->c] = (UBYTE)t->pen; t->c++;
    }
}
static void conInit(struct con *t) { memset(t, 0, sizeof(*t)); memset(t->ch, ' ', sizeof(t->ch)); t->np = 1; }
static void say(const char *s, LONG n) { while (n-- > 0) conPut(tty, (UBYTE)*s++); }

static int same(void)   /* pens compare by their text: the two consoles number them in their own order */
{
    int r, c;
    for (r = 0; r < H; r++) for (c = 0; c < W; c++)
        if (scr.ch[r][c] != ref.ch[r][c] || strcmp(scr.pens[scr.at[r][c]], ref.pens[ref.at[r][c]])) {
            printf("cell %d,%d: '%c' pen '%s', plain has '%c' pen '%s'\n", r, c, scr.ch[r][c], scr.pens[scr.at[r][c]],
                   ref.ch[r][c], ref.pens[ref.at[r][c]]);
            return 0;
        }
    return scr.r == ref.r && scr.c == ref.c && !strcmp(scr.cur, ref.cur);
}

static int frames, stopAt, landed, drawn;
static WORD waitf(WORD n) { assert(n > 0); frames += n; return (WORD)(stopAt && frames >= stopAt); }
/* a show that ran to its end has every glyph in place before the landing write (the last column aside: reveal.c
   cell() leaves it to the landing) */
static void land(void)
{
    struct con before = scr;
    int r, c, d = 0;
    landed++; say((const char *)page, len);
    for (r = 0; r < H; r++) for (c = 0; c < W; c++)
        d += (before.ch[r][c] != scr.ch[r][c] || strcmp(before.pens[before.at[r][c]], scr.pens[scr.at[r][c]])) && c != W - 1;
    if (!stopAt && d) { printf("FAIL style %s: %d cells wrong before the landing\n", names[rvStyle], d); assert(0); }
}
/* dotmatrix.c dmFlush for mode 7, on the emulated console. r0 is 0 as vtcon's ConUnit reports it (cu_YCP stays 0):
   a page drawn at that absolute row lands on the top rows, not where the cursor is */
static void flushPage(void)
{
    WORD R = row + 1, i;
    char b[16];
    if (!len) return;
    if (R > 1) {
        for (i = 0; i < R - 1; i++) say("\n", 1);
        say(b, sprintf(b, "\x9b%dA", R - 1));
        if (st[0]) say(b, sprintf(b, "\x9b%dC", st[0]));
    }
    assert(scr.c == st[0] && scr.r + R - 1 <= H - 1);
    if (st[0] > W - 1) say((const char *)page, len);
    else { struct con before = scr; rvRun(page, pos, len, st[0], R, W - 1, say, waitf, land);
           drawn += memcmp(before.ch, scr.ch, sizeof(scr.ch)) != 0; }
    layReset();
}

/* tabs, lines longer than the console, pen escapes (CSI and ESC [ forms, a reset), a backspace, a line that ends on
   the last column, more rows than the console has */
static const char text[] =
    "Hello\tworld\n"
    "A long line that is much longer than twenty columns wide.\n"
    "\x9b" "1mBold\x9b" "0m and \033[33;42mcolour\033[0m\ttab\n"
    "\n"
    "12345678901234567890\n"
    "ab\bc  spaces   here\n"
    "\x9b" "3mpen kept over\nthe page end\x9b" "m\n"
    "last line, no newline";

static void run(WORD style, int stop)
{
    const char *s;
    conInit(&scr); conInit(&ref);
    tty = &ref; say("old> ", 5); say(text, sizeof(text) - 1);
    tty = &scr; say("old> ", 5);
    rvStyle = style; frames = landed = drawn = 0; stopAt = stop; curLen = sqn = inEsc = 0; seed = 7;
    cols = W; lim = H - 2; esc = 0; col = 5; layReset();
    for (s = text; *s; s++) if (lay((UBYTE)*s)) flushPage();
    flushPage();
    if (!same() || landed < 2 || (!stop && !drawn)) {
        printf("FAIL style %s stop %d (landed %d, drawn %d)\n", names[style], stop, landed, drawn);
        assert(0);
    }
}

int main(void)
{
    {   /* chipset styles: names, help, and each copper style hides the whole page at frame 0 and shows all of it at its last frame */
        WORD k, y, x, t, Hh, ryy = 8;
        assert(NCHIP > RV_BLIT && rvFind((const UBYTE *)"fade") == RV_CHIP && rvFind((const UBYTE *)"TILES") == RV_CHIP + NCHIP - 1);
        for (k = 0; k < NCHIP; k++) assert(strstr(rvHelp, chips[k]));
        for (k = 0; k < RV_BLIT; k++) for (Hh = 8; Hh <= 512; Hh += 8) for (y = 0; y < Hh; y++) {
            t = rvChip(k, 0, y, y % ryy, y / ryy, Hh, &x);
            assert(t == 0 || x == 0);
            t = rvChip(k, rvChipFrames(k, Hh, ryy), y, y % ryy, y / ryy, Hh, &x);
            assert(t == 256 && (x == 256 || x == -256));
        }
    }

    WORD s;
    (void)beamH; (void)beamLine;
    assert(rvFind((const UBYTE *)"type") == 0 && rvFind((const UBYTE *)"Matrix") == MATRIX);
    assert(rvFind((const UBYTE *)"WORD") == WORDS && rvFind((const UBYTE *)"RISE") == NSTYLE - 1);
    assert(rvFind((const UBYTE *)"MATRI") < 0 && rvFind((const UBYTE *)"MATRIXX") < 0 && rvFind((const UBYTE *)"") < 0);
    for (s = 1; s < NSTYLE; s++) {
        assert(strstr(rvHelp, names[s]));   /* every style is in the usage text */
        run(s, 0);
        if (s != INSTANT) assert(frames > 0);
        run(s, 1); run(s, 3); run(s, 9);    /* Ctrl-C at the first wait, and later */
    }
    printf("revealtest OK: %d styles, each run to the end and stopped 3 ways, same screen as plain output\n", NSTYLE - 1);
    return 0;
}
