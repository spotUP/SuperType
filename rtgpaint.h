/* rtgpaint.h -- the rainbow on RTG screens deeper than 8 bits: no copper, so the typed rows' text pixels are
   recoloured in software (supertype.c rtgPaint, the Happy Cursor cgx method). Pure C: tests/rtgtest.c */
#ifndef RTGPAINT_H
#define RTGPAINT_H

/* the wheel position of scanline `line` below the band's top: rbCopper's walk, 3 a line from `shift`, wrapped
   without a divide (68000) */
static short rtgPos(short line, short shift)
{
    short p = shift;
    while (line-- > 0) if ((p += 3) >= WHEEL) p -= WHEEL;
    while (p < 0) p += WHEEL;
    while (p >= WHEEL) p -= WHEEL;
    return p;
}

/* a text pixel: anything not the paper, by more than the colour map's rounding. The painted colours count too,
   so the next frame repaints them and scrolled text stays in colour */
static int rtgInk(unsigned long v, unsigned long paper)
{
    int d = 0, k;
    for (k = 0; k < 24; k += 8) {
        int a = (int)(v >> k & 0xff), b = (int)(paper >> k & 0xff);
        d += a > b ? a - b : b - a;
    }
    return d > 48;
}

/* the paper of one scanline of RGB bytes: its majority colour (Boyer-Moore vote). Measured, not taken from the
   paper pen: the ROM console's window on RTG showed another colour than cu_BgPen's, so every paper pixel counted
   as ink and the whole band was painted (rig 8). Any text row is mostly paper. */
static unsigned long rtgMajor(const unsigned char *q, int w)
{
    unsigned long m = 0, v;
    int n = 0;
    for (; w > 0; w--, q += 3) {
        v = (unsigned long)q[0] << 16 | (unsigned long)q[1] << 8 | q[2];
        if (!n) { m = v; n = 1; } else if (v == m) n++; else n--;
    }
    return m;
}

/* the text's own colour: the first ink pixel of a scanline of RGB bytes outside the cursor cell's columns
   c0..c1-1 (none: c0 >= c1), or 0xffffffff when the line has none. Measured as the paper is: the pen's colour
   map entry was not the colour the console drew with (rig 8: 0e0e14 for c0c0c0 text), so the fade back and the
   restore left the text near black. Called before the first paint, so no pixel is a wheel colour yet. */
static unsigned long rtgFirstInk(const unsigned char *q, int w, unsigned long paper, int c0, int c1)
{
    int x;
    for (x = 0; x < w; x++, q += 3) {
        unsigned long v = (unsigned long)q[0] << 16 | (unsigned long)q[1] << 8 | q[2];
        if ((x < c0 || x >= c1) && rtgInk(v, paper)) return v;
    }
    return 0xffffffffUL;
}
#endif
