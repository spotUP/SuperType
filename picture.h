/* picture.h -- picture command (plan 11, M3): ILBM reader, blit into the console window, text stream, see picture.c */
#ifndef PICTURE_H
#define PICTURE_H

/* the colour chunk read (plan 11.4, docs/picture-chunks.md): none, PCHG (option B), STPC version 1
   (option D), STPC version 2 (method C, 2 planes: all 4 pens per line from a run plus per-strip changes) */
enum { PIC_CNONE, PIC_CPCHG, PIC_CSTPC, PIC_CLINE, PIC_CSLINE };
/* PIC_CSLINE (W187, owner decision 5, made by picSPrep, never read from a file): method S on a 16-colour screen whose
   1..3 obtained pens change per line at h 0. ctab = h rows of cw words 0x0RGB; word k sets pen (ccyc >> 4k) & 15
   (pens ascending); the table belongs to pens (picPensFree) */

/* mask = OR of all planes, 1 bit per pixel, bpr bytes per row (word aligned, pad bits cleared).
   depth = planes in the file. pl: NULL, or room for 2 planes (plane 0 then plane 1, bpr * h bytes each, cleared),
   filled when depth is 2. Colour: ckind; ctab = h rows of cw words 0x0RGB, cts = its bytes (0 when no table).
   PCHG: word k of row y is pen k + 1 on line y (changes expanded, state before line 0 is the CMAP); sw 0.
   STPC: word k of row y is the ink (pen 1) of strip k, sw bitmap pixels wide; pen 0 stays the paper.
   LINE: row y = the run words (pens whose bit is set in crun, ascending), then one word per strip of sw pixels:
   strip k sets pen (ccyc >> (4 + 4 * (k % n))) & 15 from its first column on, n = ccyc & 15.
   base = the CMAP pens 0..nbase-1 as 12-bit words. cerr: why the colour chunk was refused (stock pens), else NULL */
struct Pic {
    UWORD w, h, bpr; UBYTE *mask;
    UBYTE depth, ckind, nbase; UBYTE *pl;
    UWORD cw, sw; UWORD *ctab; LONG cts; UWORD base[4]; UWORD crun, ccyc;
    const char *cerr;
    UBYTE ink, paper;   /* picBlit: the pens it drew with (rfProbe), handed to the follower */
    UBYTE pb;   /* picBlit: 0, or the first of the 4 pens a 2-plane colour picture took (picGroup), handed to the follower */
    /* header pass: CMAP (ncm colours, 256 at most) and BODY in the file f (valid while f is), comp = BMHD
       compression, mplane = a mask plane follows each row */
    const UBYTE *cm, *body; ULONG blen; UWORD ncm; UBYTE comp, mplane;
    /* method S (picSPrep): spl = sdepth planes spst bytes apart (bpr * h each, cleared, chip), pens = the pens
       they use (picPensFree); both NULL when not taken */
    UBYTE *spl; LONG spst; UBYTE sdepth; struct PicPens *pens;
};

/* method S (W171 study, w171/study.md): the picture's CMAP colours reduced to the pens a screen
   gives (fixed ones first, then the obtained ones), Floyd-Steinberg dithered into planes of screen depth, no copper.
   n targets (255 at most): rgb 8 bits per gun, pen = the screen pen drawn for it. cache: 32768 bytes, 0xff = not yet
   looked up (5 bits per gun -> target index) */
#define PICS_MAX 255
/* nl: the last nl targets change per row (picLines), row y's colours = lt[y * nl ..] as 0x0RGB; 0: static */
struct PicS { UWORD n; UBYTE rgb[PICS_MAX][3]; UBYTE pen[PICS_MAX]; UBYTE *cache; UWORD nl; const UWORD *lt; };
/* cnt[256]: how many pixels use each colour index (header pass done, f still valid); NULL or an error text */
const char *picHist(const struct Pic *p, ULONG *cnt, UBYTE *idx, UBYTE *tmp);
/* s = the fixed targets: every pen 0..ncol-1 that is not mine[pen] (the ones this run obtains), colour rgb[3 * pen],
   used read-only (at most PICS_MAX) */
void picFixed(struct PicS *s, const UBYTE *rgb, const UBYTE *mine, UWORD ncol);
/* up to k colours appended to s (after its fixed targets) by weighted k-means of the used CMAP colours (the used
   colours themselves when there are k or fewer); bits12: rounded to 4 bits per gun (OCS/ECS); wk 4 * PICS_MAX
   ULONGs of work space; picHist first (it builds the distance table). Returns the count */
UWORD picPalette(const struct Pic *p, const ULONG *cnt, struct PicS *s, UWORD k, UBYTE bits12, ULONG *wk);
/* per line nl colours appended to s's fixed targets (W184 study16: k-means per row, seeded from the row above,
   the first row farthest-first; a colour nobody uses jumps to the worst-served one), 12 bits per gun (copper
   MOVEs), into lt (h * nl words 0x0RGB); sets s->n, s->nl, s->lt. wk 592 ULONGs; idx w bytes, tmp bpr bytes */
const char *picLines(const struct Pic *p, struct PicS *s, UWORD nl, UWORD *lt, ULONG *wk, UBYTE *idx, UBYTE *tmp);
/* FS dither of the picture into depth planes at pl, st bytes apart (bpr * h each, cleared by the caller): each
   pixel the pen of the nearest target. Work space: err 6 * (w + 2) WORDs, idx w bytes, tmp bpr bytes. picHist or picLines first */
const char *picDither(const struct Pic *p, struct PicS *s, UBYTE *pl, UBYTE depth, LONG st, WORD *err, UBYTE *idx, UBYTE *tmp);
/* targets f..n-1 get their pens from get (rgb -> pen, -1 none); a target without a pen is dropped, so the dither
   maps its colours onto the pens obtained and the fixed ones. Returns the new n */
UWORD picObtain(struct PicS *s, UWORD f, LONG (*get)(const UBYTE *rgb, void *ctx), void *ctx);

/* the live font table: ch[n] prints the top row "nibble n with every bit doubled" (inverse when bit n of inv);
   ch 0 = no glyph, that row uses the spaces method. rows[n] = the glyph's rows, ys high; cw = cell width */
struct PicFont { UBYTE ch[16]; UWORD inv; UBYTE rows[16][16]; WORD ys, cw; };

WORD picIsIlbm(const UBYTE *b, LONG n);
/* NULL or an error text. mask NULL: the header pass (w, h, bpr, depth, base, the colour chunk checked against its
   own length and the file, cw, sw, cts, cerr), and pl, ctab set NULL. Else ORs the planes into mask (cleared) and,
   when the caller set them after the header pass, fills pl (depth 2) and ctab (cts bytes).
   deep (W218, the console screen has 256 colours): a valid STPS chunk is read instead of BMHD planes, CMAP and
   BODY (its planes, palette and raw rows; no colour chunk), for method S (picSPrep); same value on both passes */
const char *picParse(const UBYTE *f, LONG n, struct Pic *p, UBYTE *mask, UBYTE deep);
/* W220: file access for picLoad (read/seek return 0 on failure for seek, bytes for read; seek is absolute) */
struct PicIO { LONG (*read)(void *c, UBYTE *d, LONG n); LONG (*seek)(void *c, LONG pos); UBYTE *(*alloc)(LONG n); void (*free)(UBYTE *f, LONG n); void *ctx; };
UBYTE *picLoad(const struct PicIO *io, LONG n, UBYTE deep, LONG *got);
/* table from a fixed font: row 0 at data, mod bytes per row, loc = (bit offset, width) per char lo..hi */
void picTable(struct PicFont *pf, const UBYTE *data, UWORD mod, const UWORD *loc, UWORD lo, UWORD hi, WORD ys, WORD cw);
/* the console text stream that draws p (2 screen pixels per picture pixel) at pixel x0, y0 of a cleared window */
WORD picStream(const struct Pic *p, const struct PicFont *pf, WORD x0, WORD y0, void (*put)(UBYTE));   /* 0: no memory, nothing written */

/* Kickstart 2.x+ text export (m3-export-3x.md, candidate glyph): the console keeps only its character
   map, so each 8-pixel cell is the font glyph closest to its pixels, plain or inverse. The shapes of a fixed 8-wide
   font: n glyphs ch[k] (32..126 and 160..255, ascending), ys rows each at rows[k * ys]; pc and pick are work space.
   About 4.6 KB: allocate it */
struct PicShapes { UWORD n; WORD ys; UBYTE pc[256]; UBYTE ch[224]; UBYTE rows[224 * 16]; UWORD pick[256]; };
/* the shapes from a fixed font (arguments as picTable); 0 when cw != 8, ys not 1..16 or no glyph */
WORD picShapes(struct PicShapes *s, const UBYTE *data, UWORD mod, const UWORD *loc, UWORD lo, UWORD hi, WORD ys, WORD cw);
/* the stream: per cell of the 2x1-doubled picture the closest glyph, SGR 0/7 only, LF per row, no CSI x / CSI y */
void picGlyphs(const struct Pic *p, struct PicShapes *s, void (*put)(UBYTE));

#ifndef PIC_HOST
/* picShapes from font tf; 0 when tf is not a fixed 8-wide one-colour font */
WORD picShapesFont(struct PicShapes *s, struct TextFont *tf);
/* blit p above the cursor of cu (after newlines that scroll the console); 0 when the window cannot take it.
   2 planes (p->pl, a screen of depth 2 or more): BltBitMapRastPort, pixel value = pen; method S (p->spl): a
   BltBitMapRastPort copy of every plane; else the mask by BltTemplate.
   snap: the left edge goes right to the copper grid of the screen (plan 11.6): a beam position of 4 lores pixels,
   counted from the display window's left edge (piccopper PCP_BEAMX, pcpRes), so 8 hires pixels.
   On a screen of more than 2 planes the 2-plane blit clears planes 2 and up under the picture.
   Sets *at to the window row, *ax to the window column of the picture and p->w, p->h to the drawn (clipped) size */
WORD picBlit(struct ConUnit *cu, struct Pic *p, BPTR out, WORD *at, WORD *ax, WORD snap, WORD ink);
/* the 4 pens g..g+3 (g a multiple of 4, 4..12) a 2-plane colour picture takes on a screen of `pens` colours with no
   mid-line copper slot (fNoMid): the copper sets them at h 0 for the whole scanline, so not pens 0..3 (window frame,
   Shell text, backdrop) and not the group of the text pens ink and paper. Highest group first (Workbench icons use
   4..7). 0: no such group, the picture keeps pens 0..3 (W250b) */
UBYTE picGroup(WORD pens, UBYTE ink, UBYTE paper);
/* the pen the rainbow's text is typed in where fNoMid (W254): ink + 4, when ink is 0..3, the screen has the pen and
   its frame does not draw in it (used: DrawInfo's dri_Pens); else 0. One plane apart, so clearing plane 2 of the
   typed cells puts the text back in ink; at most 7, the console's SGR colours */
WORD rbAlt(WORD ink, WORD depth, const UWORD *used, WORD n);
UBYTE fNoMid(struct ViewPort *vp, WORD depth);   /* follower.c */
/* method S for a picture of 3 or more planes on a window of 3..8 planes (header pass and the file still valid):
   pens obtained from the screen (graphics V39 ObtainPen, shared) or on Kickstart 1.x/2.x the fixed pens
   4..min(15, colours - 1) (colours saved, set, put back by picPensFree), set to the picture's best colours, plus
   every other screen colour as a read-only target (picFixed; no pen free = those alone), then the dithered planes.
   16-colour screen on graphics V39 with 1..3 pens free (W187): those pens exclusive, their colours per line
   (picLines), p->ctab/ckind PIC_CSLINE for the follower's copper.
   Sets p->spl, p->spst, p->sdepth, p->pens; 0 when not taken (screen too shallow, RTG, no memory): the old path */
WORD picSPrep(struct Pic *p, struct Window *win);
/* 1 when win's screen has 256 colours on planar bitmaps (V39+): picParse's deep */
UBYTE picDeep(struct Window *win);
/* the pens back to the screen (released, or the saved colours set) when it is still open, then pp freed */
void picPensFree(struct PicPens *pp);
/* the table from font tf: the spaces method only when tf is not a fixed 8-wide one-colour font */
void picFont(struct PicFont *pf, struct TextFont *tf);
#endif

#endif
