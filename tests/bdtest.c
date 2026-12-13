/* host self-check of border.h: BORDER=ON|OFF parses in any case, the slash line, and a command only when the
   window's border differs: make bdtest */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../border.h"

int main(void)
{
    assert(bdWant("ON") == 1 && bdWant("on") == 1 && bdWant("On") == 1);
    assert(bdWant("OFF") == 0 && bdWant("off") == 0 && bdWant("oFf") == 0);
    assert(bdWant(0) == -1 && bdWant("") == -1 && bdWant("o") == -1 && bdWant("one") == -1 && bdWant("of") == -1
           && bdWant("offf") == -1 && bdWant("yes") == -1);
    assert(!strcmp(bdLine(1), "/border on") && !strcmp(bdLine(0), "/border off"));
    assert(bdNeed(0, 0) && !bdNeed(0, 1));    /* OFF: only a bordered window changes */
    assert(bdNeed(1, 1) && !bdNeed(1, 0));    /* ON: only a borderless one */
    assert(!bdNeed(-1, 0) && !bdNeed(-1, 1)); /* no BORDER: never */
    puts("bdtest: ok");
    return 0;
}
