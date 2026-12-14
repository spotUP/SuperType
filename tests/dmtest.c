/* host self-check of dotmatrix.c's page layout: make test */
#include <assert.h>
#include <stdio.h>
typedef short WORD; typedef long LONG; typedef unsigned char UBYTE; typedef unsigned short UWORD;
#include "../dotmatrix.c"
static void feed(const char *s) { while (*s) lay((UBYTE)*s++); }
int main(void)
{
    cols = 10; col = 3; layReset();
    feed("ab\n");                       /* row 0 starts at the console's column */
    assert(row == 1 && st[0] == 3 && en[0] == 5 && st[1] == 0 && en[1] == 0);
    feed("\x9b" "1mx" "\x9b" "0m\tz\n"); /* escapes take no cell, tab to 8 */
    assert(row == 2 && en[1] == 9);
    feed("0123456789AB");               /* 12 printable at 10 columns: wraps */
    assert(row == 3 && en[2] == 10 && en[3] == 2 && col == 2);
    layReset();
    assert(len == 0 && row == 0 && st[0] == 2 && en[0] == 2);
    { int i, full = 0; for (i = 0; i < 70 && !full; i++) full = lay('\n'); assert(full && row == MAXROWS - 1); }
    /* FALLINGROWS: a line longer than the width that wraps on the page's last row: the wrapped glyph is on that
       row's first cell and ends the page, so the next page starts at column 1 where the console is (it had no cell,
       the next page began at column 10, never the console's, and printed plain: old text never cleared) */
    { int full = 0; const char *s = "0123456789A";
      cols = 10; lim = 3; col = 0; layReset(); feed("\n\n");
      while (*s && !full) full = lay((UBYTE)*s++);
      assert(full && !*s && row == 3 && col == 1 && pos[len - 1] == (3 << 8 | 0) && page[len - 1] == 'A');
      layReset(); assert(st[0] == 1);
      lim = MAXROWS - 1; }
    /* copper h: KS 1.3 rig 31 screen (diw 0x81, LeftEdge 0, XROrigin 4, hires): text left must wait at h >= 0x40 */
    assert(beamH(0x81, (0 + 4 + 1) >> 1, LEAD13, 1) == 0x40);
    assert(beamH(0x81, (0 + 4 + 1) >> 1, LEAD, 1) == 0x3C);   /* 3.x keeps today's step */
    /* SCANNER/PRINTER on a laced screen sat high and right (owner, 640x512x8): waits take the screen row, never the
       halved field line; band rows y, y + 2 from an odd start land on distinct field lines once graphics halves them */
    assert(waitRow(201, 1) == 200 && waitRow(203, 1) == 202 && (waitRow(201, 1) >> 1) + 1 == (waitRow(203, 1) >> 1));
    assert(waitRow(201, 0) == 201);   /* non-laced unchanged */
    { int px, up; for (px = -40; px < 400; px++) for (up = 0; up < 2; up++) {   /* 3.x: same as the old inline maths */
        int x = 0x81 + px - 11, h = ((x + (up ? 3 : 0)) >> 2) << 1;
        assert(beamH(0x81, px, LEAD, up) == (h < 0 ? 0 : h > 0xe2 ? 0xe2 : h)); } }
    /* SCANNER colours (draft effects.js scanner-beam, bg 0x05a, fg 0xfff as the 1.3 shell) */
    assert(cmix(0x000, 0xfff, 0) == 0x000 && cmix(0x000, 0xfff, 256) == 0xfff && cmix(0x4c4, 0x4c4, 99) == 0x4c4);
    { UWORD bc = 1, tc = 1; int d;
      assert(beamLine(41, 0x05a, 0xfff, &bc, &tc) == 0 && bc == 1 && tc == 1);       /* far above: plain text */
      assert(beamLine(-8, 0x05a, 0xfff, &bc, &tc) == 1 && tc == 0x05a && bc == 1);    /* far below: hidden */
      assert(beamLine(-1, 0x05a, 0xfff, &bc, &tc) == 2 && bc == tc);                  /* glow ahead hides text */
      assert(beamLine(-7, 0x05a, 0xfff, &bc, &tc) == 2 && tc == cmix(0x4c4, 0x05a, 224));
      assert(beamLine(0, 0x05a, 0xfff, &bc, &tc) == 2 && bc == 0xbfb && tc == 0xfff); /* the beam */
      assert(beamLine(40, 0x05a, 0x123, &bc, &tc) == 2 && bc == 0x05a && tc == 0x123); /* afterglow ends on stock */
      assert(beamLine(14, 0x05a, 0xfff, &bc, &tc) == 2 && bc == 0x05a);
      for (d = -8; d <= 40; d++) { assert(beamLine(d, 0x05a, 0xfff, &bc, &tc) > 0); assert(tc <= 0xfff && bc <= 0xfff); } }
    { UWORD line[100], ink[100]; int r;   /* SCANNER on the overlay plane: beam at page line 70 over lines 20..119 */
      beamRows(20, 100, 4 * 70, 2, 0x05a, 0xfff, line, ink);
      for (r = 0; r < 100; r++) {
          UWORD bc = 0x05a, tc = 0xfff;
          beamLine(70 - (20 + r), 0x05a, 0xfff, &bc, &tc);
          assert(line[r] == bc && ink[r] == tc); }
      assert(line[0] == 0x05a && ink[0] == 0xfff);   /* 50 lines above the beam: plain text on the stock background */
      assert(line[50] == 0xbfb && ink[50] == 0xfff);  /* the beam line */
      assert(line[99] == 0x05a && ink[99] == 0x05a); } /* far below: text hidden in the background colour */
    { UWORD line[100], ink[100]; int r;   /* interlace scanner keeps the draft's speed: d in beam lines (2 page lines) */
      beamRows(20, 100, 4 * 70, 3, 0x05a, 0xfff, line, ink);
      for (r = 0; r < 100; r++) {
          UWORD bc = 0x05a, tc = 0xfff;
          beamLine((WORD)((4 * 70 - 4 * (20 + r)) >> 3), 0x05a, 0xfff, &bc, &tc);
          assert(line[r] == bc && ink[r] == tc); }
      assert(line[0] == 0x05a && ink[0] != 0xfff && line[99] == 0x05a && ink[99] == 0x05a);   /* 25 beam lines up: ink still fading; hidden below */
      assert(line[34] != 0x05a); }   /* 16 page lines above the beam = 8 beam lines: afterglow still on (lace) */
    /* PRINTER on AGA: no dark characters ahead of the head (W203-b). Every scanline state is one of the three
       exact banks, never a 12-bit half; a move lands 4 colour clocks after the previous one at the earliest. Head
       moving right: from b on the row is hidden, a..b ink; moving left: up to a hidden; a hidden row hides L..R;
       R back to stock */
    { WORD L = 0x30, R = 0xd0, dir, hc, h[4], n, k, x; UWORD v[4], bc4 = 0x0011, cur;
      for (dir = -1; dir <= 1; dir++)
          for (hc = L; hc <= R; hc += 2) {
              WORD a = dir > 0 ? hc - 16 : hc, b = dir > 0 ? hc : hc + 16, land[4];
              if (a < L) a = L;
              if (b > R) b = R;
              n = maskZones(h, v, dir, L, R, dir ? a : L, dir ? b : L, bc4);
              for (k = 0; k < n; k++) {
                  land[k] = k && land[k - 1] + 4 > h[k] ? land[k - 1] + 4 : h[k];
                  assert(!k || h[k] > h[k - 1]);
                  assert(v[k] == bc4 || v[k] == (bc4 ^ 0x4000) || v[k] == (bc4 ^ 0x2000));
              }
              assert(n && v[n - 1] == bc4 && h[n - 1] <= R);   /* stock again by R */
              for (x = L; x < R; x++) {
                  for (cur = bc4, k = 0; k < n && land[k] <= x; k++) cur = v[k];
                  if (!dir) assert(cur == (bc4 ^ 0x2000));
                  else if (dir > 0 && x >= b && x >= a + 4) assert(cur == (bc4 ^ 0x2000));
                  else if (dir > 0 && x >= a && x < b) assert(cur == (bc4 ^ 0x4000));
                  else if (dir < 0 && x < a) assert(cur == (bc4 ^ 0x2000));
                  else if (dir < 0 && x >= a + 4 && x < b) assert(cur == (bc4 ^ 0x4000));
              }
          } }
    /* PRINTER AGA banks: the loaded bank is the one the XOR shows, or hidden rows show unloaded registers as
       paper (W232: bk << 14 loaded 64.. and 128..) */
    assert(bankBits(XH) == 0x2000 && bankBits(XI) == 0x4000);
    assert(((bankBits(XH) >> 13) << 5) == XH && ((bankBits(XI) >> 13) << 5) == XI);
    puts("[OK] dmtest");
    return 0;
}
