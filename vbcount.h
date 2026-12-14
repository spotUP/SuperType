/* vbcount.h -- the frame counter every effect reads. GfxBase->VBCounter is V39 (GfxBase offset 500, past the end of
   the 1.3 and 2.x GfxBase): read below 39 it is whatever memory follows the library base, and CARRIERS waited
   forever on it for a landing on Kickstart 1.3. Below 39 a VERTB interrupt server (supertype.c vbi, vtasm.s vbInt)
   counts real frames into stVB instead, so a step that overruns a frame skips ahead as on 3.x (counting tick()'s
   WaitTOFs made RASTERBARS type 5x slow on a 1.3 68000). Needs GfxBase in scope. */
#ifndef VBCOUNT_H
#define VBCOUNT_H
/* Clear the window and home the cursor. Not FF: vtcon in its xterm personality (UP-Term's shell) takes FF as a line
   feed, as a VT100 does, so no effect started on a cleared window there. console.device knows both since 1.3. */
#define ST_CLS "\033[H\033[J"
extern volatile ULONG stVB;   /* bumped by the interrupt below 39 */
#define VBNOW() (GfxBase->LibNode.lib_Version >= 39 ? GfxBase->VBCounter : stVB)
/* An effect whose picture depends only on its step number: fxSync() right before the loop (the set-up time is not
   lag), then for (f = first; f <= end; f = fxNext(f, st, end)) with one wait(st) in each turn. On a machine too slow
   for every step the late ones are passed over, so the effect keeps its length (W245); end is always drawn. */
void fxSync(void);
WORD fxNext(WORD f, WORD st, WORD end);
#endif
