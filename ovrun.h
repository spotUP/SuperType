/* ovrun.h -- the copper words ovFlip (overlay.c) finds and rewrites; after overlay.h. Pure, host-tested: tests/ovtest.c */

/* The band's pointer and colour moves as copper words (register, value): ovRunSet writes them for a plane at p in
   colour c24, returns the move count (at most OV_RUN); build (overlay.c) emits the same moves in the same order. */
#define OV_RUN 36
static WORD ovRunSet(UWORD *w, WORD d, WORD aga, UWORD bc3, ULONG p, ULONG c24)
{
    WORD i, k = 0, n = 1 << d;
    w[k++] = 0xe0 + 4 * d; w[k++] = (UWORD)(p >> 16);
    w[k++] = 0xe2 + 4 * d; w[k++] = (UWORD)p;
    for (i = 0; i < n; i++) { w[k++] = 0x180 + 2 * (n + i); w[k++] = ovHi(c24); }
    if (aga) {
        w[k++] = 0x106; w[k++] = bc3 | 0x200;
        for (i = 0; i < n; i++) { w[k++] = 0x180 + 2 * (n + i); w[k++] = ovLo(c24); }
        w[k++] = 0x106; w[k++] = bc3;
    }
    return k >> 1;
}
/* do the k moves of run stand at w? register and value: a list merged again from older values is no match */
static WORD ovRunAt(const UWORD *w, const UWORD *run, WORD k)
{
    for (; k > 0; k--, w += 2, run += 2)
        if ((w[0] & 1) || (w[0] & 0x1fe) != run[0] || w[1] != run[1]) return 0;
    return 1;
}
/* the run in a hardware copper list of max instructions, NULL without it */
static UWORD *ovRunFind(UWORD *w, LONG max, const UWORD *run, WORD k)
{
    for (; max >= k && w[0] != 0xffff; max--, w += 2) if (ovRunAt(w, run, k)) return w;
    return NULL;
}
