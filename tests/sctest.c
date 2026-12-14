/* host self-check of the Sprite Carriers flight path (sprites.c scPath): run with make sctest */
#include <stdio.h>
#include <stdlib.h>
typedef short WORD; typedef unsigned short UWORD; typedef signed char BYTE; typedef unsigned char UBYTE;
typedef long LONG; typedef unsigned long ULONG;
#ifndef SC_HOST
#define SC_HOST
#endif
#include "../sprites.c"

static int bad;
static void eq(const char *what, int got, int want)
{
    if (got != want) { printf("FAIL %s: got %d, want %d\n", what, got, want); bad++; }
}

int main(void)
{
    WORD x, y, t, top = 1000;
    /* a flight from the left edge to a cell: starts at the start, lands exactly on the cell */
    scPath(0, 100, 320, 60, 0, &x, &y); eq("start x", x, 0); eq("start y", y, 100);
    scPath(0, 100, 320, 60, DUR, &x, &y); eq("land x", x, 320); eq("land y", y, 60);
    /* the arc lifts the carrier 30 lines above the straight line at most, at mid flight */
    for (t = 0; t <= DUR; t++) { scPath(50, 200, 50, 200, t, &x, &y); if (y < top) top = y; }
    eq("peak lift", 200 - top, 30);
    scPath(50, 200, 50, 200, DUR / 2, &x, &y); eq("mid flight lift", 200 - y, 30);
    /* the path is not clamped to the window's box: a carrier from above the window starts above it, the arc lifts a
       row-0 carrier over the top edge, and it lands on its cell even where the doubled glyph pokes out of the box
       (rig 32: 'S' due at 0,24 stopped at the box corner 6,28) */
    scPath(100, 4, 0, 24, 0, &x, &y); eq("starts above the window", y, 4);
    scPath(100, 4, 0, 24, DUR / 2, &x, &y); if (y >= 24) { printf("FAIL arc squashed: y %d\n", y); bad++; }
    scPath(100, 4, 0, 24, DUR, &x, &y); eq("row 0 lands on its cell x", x, 0); eq("row 0 lands on its cell y", y, 24);
    /* what is outside the box (x0 6, y0 28, right 610, bottom 226; hires, not laced, 16 sprite lines) is cut */
    { WORD ox, oy, nc, nl, nx, ny;
      scClip(0, 24, 6, 28, 610, 226, 1, 0, 16, &ox, &oy, &nc, &nl, &nx, &ny);
      eq("lines above the top cut", oy, 4); eq("lines left", nl, 12); eq("sprite starts on the top edge", ny, 28);
      eq("columns left of the box cut", ox, 3); eq("columns left", nc, 13); eq("sprite starts on the left edge", nx, 6);
      scClip(100, 4, 6, 28, 610, 226, 1, 0, 16, &ox, &oy, &nc, &nl, &nx, &ny); eq("wholly above: nothing shows", nl <= 0, 1);
      scClip(100, 100, 6, 28, 610, 226, 1, 0, 16, &ox, &oy, &nc, &nl, &nx, &ny);
      eq("inside: nothing cut", ox + oy + (nc != 16) + (nl != 16) + (nx != 100) + (ny != 100), 0);
      scClip(600, 220, 6, 28, 610, 226, 1, 0, 16, &ox, &oy, &nc, &nl, &nx, &ny); eq("right cut", nc, 5); eq("bottom cut", nl, 6);
      scClip(100, 20, 6, 28, 610, 226, 1, 1, 16, &ox, &oy, &nc, &nl, &nx, &ny); eq("laced: two lines a sprite line", oy, 4);
      eq("laced sprite start", ny, 28); }
    /* the ease never goes backwards, so a carrier never turns round */
    for (t = 1; t <= DUR; t++) if (ease[t] < ease[t - 1]) { printf("FAIL ease at t=%d\n", t); bad++; }
    /* carriers never draw over the left or top border: where MoveSprite really puts the sprite's first pixel
       (x halved on high resolution, y on laced, low bit dropped, then one sprite pixel to the left) is inside */
    { WORD hs, lace, l, ex, ey;
      for (hs = 0; hs <= 2; hs++) for (lace = 0; lace <= 1; lace++) for (l = 0; l < 40; l++) {
          scEdge(l, l, hs, lace, &ex, &ey);
          if (((ex >> hs) << hs) - (1 << hs) < l || ((ey >> lace) << lace) < l || ex - l > 2 * (1 << hs) || ey - l > lace) {
              printf("FAIL border at hs=%d lace=%d edge %d: x0 %d y0 %d\n", hs, lace, l, ex, ey); bad++; } } }
    /* carriers follow the text: every glyph of a text with newlines, tabs, a carriage return and a wrap lands on
       its own cell, a new y for every row, without reading the console's cursor back (rig 32: one y for all) */
    { static const char text[] = "ab\n\tc\rd\nefghijklmn\n\n\nz";
      static const WORD wcol[] = { 0, 1, 8, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 0, 0 }, wrow[] = { 0, 0, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 4 };
      WORD col = 0, row = 0, n = 0, i, cols = 9, ymax = 4;
      for (i = 0; text[i]; i++) {
          UBYTE c = (UBYTE)text[i];
          if (c < ' ' || col >= cols) { scMove(c, cols, ymax, &col, &row); if (c < ' ') continue; }   /* as scPut */
          else col++;
          scPath(0, 0, scCell(13, 8, col - 1, 16), scCell(31, 8, row, 16), DUR, &x, &y);
          eq("glyph lands on its column", x, 13 + 8 * wcol[n] - 4); eq("glyph lands on its row", y, 31 + 8 * wrow[n] - 4);
          n++;
      }
      eq("every glyph of the text landed", n, 15);
      for (col = row = i = 0; text[i]; i++) scMove((UBYTE)text[i], cols, ymax, &col, &row);   /* every byte, as put() */
      eq("counted cursor col after the text", col, 1); eq("counted cursor row after the text", row, 4);
      col = 5; row = 2; scMove('\f', cols, ymax, &col, &row); eq("form feed col", col, 0); eq("form feed row", row, 0); }
    {   /* landing size: the last frame before the text is the cell, 1:1 in height, on the cell's top */
        UWORD f[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, o[32];
        WORD j, same = 0, ry = 8, h, top = scCell(30, ry, 3, ry);
        eq("full height in flight", scHeight(16, DUR - SHRINK), 16);
        eq("shrinks while it comes down", scHeight(16, DUR - 4) < 16 && scHeight(16, DUR - 4) > 8, 1);
        h = scHeight(16, DUR);
        eq("lands as high as the cell", h, ry);
        eq("laced: lands as high as the cell", scHeight(8, DUR) << 1, ry);
        eq("landing frame needs no centring", scOff(h, 0, ry), 0);
        scPath(100, 4, 0, top, DUR, &x, &y); eq("landing frame on the cell top", y - scOff(h, 0, ry), 30 + 3 * ry);
        eq("in flight twice the cell, centred", scOff(16, 0, ry), 4);
        scLines(f, 8, o, 8); for (j = 0; j < 8; j++) same += o[j] == f[j]; eq("cell height: font lines 1:1", same, 8);
        scLines(f, 8, o, 16); for (same = 0, j = 0; j < 16; j++) same += o[j] == f[j >> 1]; eq("twice: every line doubled", same, 16);
        scLines(f, 8, o, 12); eq("squashed: first and last line kept", o[0] == 1 && o[11] == 8, 1);
    }
    /* band BPLCON3 (rig 32: band wrote 0C60 where the screen loads 0C20): the screen's value with bank and LOCT
       cleared, SPRES kept without carriers on lores; carriers on hires get hires sprites, super hires super hires */
    eq("band keeps screen BPLCON3 on lores", scBplcon3(0x0c20, 0), 0x0c20);
    eq("band clears bank and LOCT", scBplcon3(0xe220, 0), 0x0020);
    eq("carriers on hires: SPRES hires", scBplcon3(0x0c20, 1), 0x0ca0);
    eq("carriers on super hires: SPRES super hires", scBplcon3(0x0c60, 2), 0x0ce0);
    if (bad) return 1;
    printf("[OK] sctest: start, landing, arc peak 30, no clamp, clip to the window, border edge, ease, a landing frame the cell's own size and a landing on every glyph's own cell all hold over %d frames\n", DUR);
    return 0;
}
