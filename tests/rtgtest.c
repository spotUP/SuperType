/* host self-check of rtgpaint.h: the per-line wheel walk matches rbCopper's, and the ink test */
#include <stdio.h>
#define WHEEL 192
#include "../rtgpaint.h"

int main(void)
{
    int bad = 0, shift, line;
    for (shift = -WHEEL; shift < 2 * WHEEL; shift += 7) {
        int p = shift;   /* rbCopper: p = shift wrapped, then += 3 a line, wrapped */
        while (p < 0) p += WHEEL;
        while (p >= WHEEL) p -= WHEEL;
        for (line = 0; line < 600; line++) {
            if (rtgPos((short)line, (short)shift) != p) { printf("[ERROR] shift %d line %d: %d != %d\n", shift, line, rtgPos((short)line, (short)shift), p); bad++; break; }
            if ((p += 3) >= WHEEL) p -= WHEEL;
        }
    }
    if (rtgInk(0x000000, 0x000000) || rtgInk(0x0a0a0a, 0x000000)) { printf("[ERROR] paper counted as ink\n"); bad++; }
    if (!rtgInk(0xffffff, 0x000000) || !rtgInk(0xffff5a, 0xffffff) || !rtgInk(0x00aaaa, 0x000000)) { printf("[ERROR] ink missed\n"); bad++; }
    {   /* a text line: paper majority wins over glyph pixels and a cursor block */
        unsigned char l[3 * 10] = { 0,0,0, 255,255,255, 0,0,0, 255,255,255, 0,0,0, 0,0,0, 170,170,170, 0,0,0, 0,0,0, 255,255,255 };
        if (rtgMajor(l, 10) != 0) { printf("[ERROR] paper vote %06lx\n", rtgMajor(l, 10)); bad++; }
        /* the text's colour: the first ink outside the cursor cell (here the white block at 1), none on a bare line */
        if (rtgFirstInk(l, 10, 0, 1, 2) != 0xffffff || rtgFirstInk(l, 10, 0, 1, 4) != 0xaaaaaa
            || rtgFirstInk(l, 3, 0, 1, 2) != 0xffffffffUL || rtgFirstInk(l, 10, 0, 0, 0) != 0xffffff) { printf("[ERROR] first ink\n"); bad++; }
    }
    printf(bad ? "[ERROR] rtgtest\n" : "[OK] rtgtest\n");
    return bad != 0;
}
