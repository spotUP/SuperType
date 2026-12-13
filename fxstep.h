/* fxstep.h -- which step an effect draws next; pure, host-tested: tests/fxtest.c. The clock side is fxNext
   (supertype.c, declared in vbcount.h). */
#ifndef FXSTEP_H
#define FXSTEP_H
/* After step f, of st frames each at SPEED 100: the step that is due now. credit is the time left over after the
   wait (100 = one frame): every whole step in it is passed over, not drawn late. The last step, end, is always
   drawn; after it end + 1 ends the loop. */
static WORD fxAhead(LONG *credit, WORD f, WORD st, WORD end)
{
    LONG need = st * 100;
    if (f >= end) return end + 1;
    for (f += st; f < end && *credit >= need; f += st) *credit -= need;
    return f > end ? end : f;
}
#endif
