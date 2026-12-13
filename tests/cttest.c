/* cttest.c -- host test for cracktro.c: star wrap, scroller x and sine y, slide ease, scroller message */
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned long ULONG; typedef unsigned char UBYTE;
#include "../rasterbars.c"
#include "../cracktro.c"

int main(void)
{
    WORD i, f, prev, y;
    UBYTE m[64];
    assert(ctStar(0, 1, 320) == 319 && ctStar(5, 3, 320) == 2 && ctStar(3, 3, 320) == 0);
    assert(ctCharX(0, 0, 320) == 320 && ctCharX(2, 10, 320) == 312);
    for (f = 0; f < 600; f += 7)
        for (i = -16; i < 336; i += 5) { y = ctCharY(i, f, 100); assert(y >= 70 && y <= 130); }
    assert(ctEase(0, 256) == 0 && ctEase(36, 256) >= 254 && ctEase(36, 256) <= 256);
    for (prev = 0, i = 1; i <= 36; i++) { y = ctEase(i, 256); assert(y >= prev); prev = y; }
    WORD n = ctMsg(m, sizeof(m), (const UBYTE *)"t.txt", (const UBYTE *)"ab\nc\x01" "d", 6);
    m[n] = 0;
    assert(strcmp((char *)m, "   SUPER TYPE PRESENTS T.TXT ... AB CD   ") == 0);
    n = ctMsg(m, 30, (const UBYTE *)"x", (const UBYTE *)"long text that will not fit here", 32);
    assert(n <= 30 && memcmp(m + n - 3, "   ", 3) == 0);
    printf("[OK] cttest: star wrap, scroller x/y in band, ease 0..%d monotonic, message filter and cap\n", ctEase(36, 256));
    return 0;
}
