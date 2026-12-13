# Picture file chunks (Super Type picture mode)

Written by `tools/picture_convert.py` (P3), read by the C reader (P4). All integers are big-endian.
"Decided in P3" marks a choice the plan (11.3, 11.4) left open. The plan fixes only: STPC holds strip width, slots per
line, then one 12-bit word per slot per line.

## File layout

`FORM <u32 size> ILBM`, then chunks in this order: `BMHD`, `CMAP`, `CAMG`, one colour chunk (`PCHG` or `STPC`), `STPS`, `BODY`.
Every chunk is `tag[4] u32 length data`, plus one pad byte when length is odd (the pad is not in length). The FORM size
is the file size minus 8. A reader must walk by tag, skip unknown tags, and not rely on the order (decided in P3: the
writer's order is fixed, the reader's is not).

- `BMHD` (20 bytes, standard): u16 width, u16 height, i16 x, i16 y, u8 planes, u8 masking (0), u8 compression, u8 pad,
  u16 transparent, u8 xAspect, u8 yAspect, i16 pageWidth, i16 pageHeight.
  Decided in P3: compression is always 0 (raw rows); planes is 2 with PCHG and STPC version 2, 1 with STPC version 1. Aspect: hires 5:11, hires-laced and
  lores 10:11. Sizes: 640x256 hires, 640x512 hires-laced, 320x256 lores (the picture is padded with paper, not cropped).
- `CMAP`: 2^planes entries of 3 bytes (R,G,B, 8-bit). Always the stock pens (Kickstart 2.0+ or 1.3 set), every byte a
  multiple of 17 (the 12-bit value with the nibble doubled), so any viewer and the one-colour path show it correctly.
  Pen 0 is the paper and is never changed by PCHG or STPC version 1; STPC version 2 (method C) changes it per line.
- `CAMG`: u32, 0x8000 hires, 0x4 laced, 0 lores (viewer hint only).
- `BODY`: raw, per row: plane 0 then plane 1 (when 2), each `((width+15)/16)*2` bytes, MSB is the left pixel. Row
  count is `height`.

## STPC (option D, private, decided in P3)

Size = 16 + 2 * lineCount * slots, always even. Header (all u16):

| Offset | Size | Field | Meaning |
|---|---|---|---|
| 0 | 2 | version | 1 |
| 2 | 2 | flags | bit 0 = words are 0x0RGB 12-bit (always set); other bits 0 |
| 4 | 2 | firstLine | first picture line the table covers (0 today) |
| 6 | 2 | lineCount | number of lines in the table (= BMHD height) |
| 8 | 2 | slots | strips per line, S (40 default; 10, 20 allowed; must divide the width) |
| 10 | 2 | stripWidth | bitmap pixels per strip = width / S (16 for hires S=40; 8 for lores S=40) |
| 12 | 2 | register | pen whose colour the strip sets: 1 (the ink; the 1-plane bit value 1) |
| 14 | 2 | reserved | 0 |

Data at offset 16: `lineCount` rows of `slots` u16 words, line-major, strip 0 (leftmost) first. Word = `0x0RGB`
(4 bits per gun, the OCS COLORxx format, so it can be copied straight into a copper MOVE). Strip k of line y covers
bitmap x in `[k*stripWidth, (k+1)*stripWidth)`. Row y starts at `data + y*slots*2`: advance a pointer by `slots*2` per line,
no multiply per pixel. The paper is CMAP pen 0, the same for every strip; the ink word replaces pen 1 only.
A reader that cannot do copper ignores the chunk and shows the CMAP pens. The command snaps the picture's left edge to the
8-pixel copper grid (plan 11.6); the table is relative to the picture, not the screen.

## STPC version 2 (method C, 2 planes, decided 2026-12-06)

Replaces the converter's 2-plane path (option D's 1-plane STPC stays as version 1; the reader takes version 1 only on
1 plane and version 2 only on 2 planes, an older SuperType refuses version 2 by its header check). Header as version 1
except: version = 2; offset 12 `run` = bit mask of the pens set once per line left of the picture; offset 14 `cycle` =
bits 0-3 the count n (1..3), then pen i of the cycle at bits 4+4i. Every pen 0..3 is in `run` or the cycle, the cycle's
first pen is not in `run`, no bits past the cycle.

Data: per line, the run words (one per set bit of `run`, pens ascending), then `slots` strip words. Strip k's word sets
pen `cycle[k % n]` from the strip's first column on; the pen keeps it until its next strip. So a line is
`popcount(run) + slots` words. Variants the converter writes (it picks the one with the lower error per picture):

- C1: run 0b0111 (pens 0..2 per line), cycle (3): pen 3 per 16-pixel strip. Header word 14 = 0x31.
- C2: run 0b1011 (pens 0, 1, 3 per line), cycle (2, 3): pens 2 and 3 alternate, each one per 32 pixels. Header word 14
  = 0x322.

Copper per line: 3 run MOVEs (one MOVE before the picture, sorted by register so pen 0 first), 40 strip MOVEs, 4 put-back
MOVEs (`PCP_REST`, the picture's right edge) = 47, within `PCP_LINEMOVES` (56). The follower caps a wider table there.

## STPS (method S on 256-colour screens, private, decided 2026-12-06, W218)

The same picture a second time, deep, for a console screen with 256 colours (depth 8, planar). Such a screen has
enough pens that a copper picture is not needed: SuperType obtains pens (ObtainPen, best effort), Floyd-Steinberg
dithers this picture onto the pens it got plus the screen's other colours (read-only targets), blits 8 planes and
writes no copper. Every other screen depth ignores STPS and shows the 1- or 2-plane picture with its colour chunk,
so one file works on 4-, 16- and 256-colour screens.

- u16 version (1), u16 planes (3..8; the converter writes 8), u16 ncol (1..256), u16 reserved (0).
- ncol * 3 bytes R,G,B (8-bit), plus one pad byte when ncol * 3 is odd.
- Raw rows, uncompressed, no mask plane: `height` rows of `planes` planes of `((width+15)/16)*2` bytes, MSB left.
  Width and height are BMHD's.
- The chunk length must be exactly 8 + palette (padded) + rows. Anything else (wrong version, planes, ncol, reserved
  or length) and the reader skips STPS and keeps the normal picture.
- Converter: PIL median cut to 256 colours, no dither (the Amiga dithers once, onto the pens it really got).
- Cost: hires 640x256 adds about 164 KB to the file and to the loaded copy (lores about 82 KB). On a 512 KB machine
  that can fail to load; such a machine never has a 256-colour screen, but the file is still read whole.

## PCHG (option B, standard, decided in P3: the variant below)

Standard PCHG, uncompressed, 12-bit, no alpha, no 32-bit changes. Header (18 bytes): u16 compression = 0, u16 flags = 1
(PCHGF_12BIT), i16 startLine = 0, u16 lineCount = height, u16 minReg = 1, u16 maxReg = k (pens changed: 1..3 for
k = 3), u16 maxChanges (largest list on any line), u32 totalChanges.
Then `ceil(lineCount/32)` u32 line-mask words (bit 31 of the first word is line 0; a set bit means that line has a change
list), then one list per set bit in line order: u8 smallChanges, u8 bigChanges (always 0), then `smallChanges` u16 words
`(pen << 12) | 0xRGB` where pen is 1..3 (the pen number is stored directly in the top nibble; minReg is 1). Changes are cumulative: they apply from that line down, until changed again; the state before line 0 is
CMAP. A line that is not in the mask keeps the state of the line above. The converter lists only pens whose colour
differs from the line above. The reader can expand to a full per-line table, or feed copper MOVEs from the lists.
Not checked against the Vigna PCHG text (not in the repo); the converter's own decoder agrees with its writer.

## Open points for the C reader

- STPC reader needs the whole table in memory (about 16 KB for 200x40 words, 2 * height * slots).
- A picture whose width is not slots * stripWidth is malformed: refuse the colour chunk, keep stock pens.
- Method B with k < 3 leaves the unused pens at their CMAP colours.
