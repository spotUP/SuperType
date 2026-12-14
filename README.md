# SuperType

`Type` with effects for the Amiga Shell. Kickstart 1.3 or later, 68000 or better, one file of about 172 KB. With no
effect switch it is a human typist with a rainbow pen.

    SuperType FROM/M,TO/K,COLOUR=RAINBOW|NONE,SPEED/K/N,SEED/K/N,PLAIN/S,SCRIPT/S,QUIT/S,PRINTER/S,PICTURE/S,
              FALLINGROWS/S,CARRIERS/S,SCANNER/S,RASTERBARS/S,COPPERLETTERS/S,BLACK/S,EAT/S,BARRELROLL/S,WOBBLE/S,
              MELT/S,SHATTER/S,VECTOR/S,CRACKTRO/S,CLICK/S,ONCE/S,REVEAL=<style>,BORDER=ON|OFF,SHOWREEL/S,
              BACKGROUND/S,KEEP=ON|OFF

## Install

Copy `SuperType` to `C:` or any drawer in your path. It needs no library or configuration file.

## Use

- Types the files into the current shell window at a typewriter rate. It pauses at punctuation and newlines.
  About 1 key in 40 is a typo, corrected with a backspace. The result is always the plain text, as `Type` writes it.
- While it types, a copper list re-colours the console text pen on every scanline of the typed rows as a scrolling
  rainbow.
- `KEEP=ON` (default): the rainbow stays on the typed rows after SuperType ends and follows them when the window
  scrolls. It goes away when the window is cleared or closed, or with `SuperType QUIT`. The cursor row is not kept.
  A kept rainbow and a followed picture replace each other. `KEEP=OFF`: the rainbow holds, fades back to the pen's
  own colour and is removed.
- `SPEED` is a percentage (100 = default, 10..2000). `SEED` makes the typos and pauses repeatable.
- `PLAIN`, `TO`, or redirected output: a plain byte copy, no timing.
- `COLOUR=NONE`: typewriter without the rainbow.
- The rainbow needs Kickstart 3.0 or later (graphics.library 39). On Kickstart 1.3 and 2.x `COLOUR=RAINBOW` is
  accepted and SuperType types with the stock pens.
- Every effect mode (colour rainbow, PRINTER, FALLINGROWS, CARRIERS, SCANNER, RASTERBARS, COPPERLETTERS, PICTURE,
  BARRELROLL, WOBBLE, VECTOR) clears the Shell window first (form feed); EAT and SHATTER take the old text away
  themselves and clear after. Plain typing and `PLAIN`/`TO`/piped output do not.
- `CRACKTRO`: a cracktro intro (starfield, copper bars, logo, sine scroller) on its own screen, then the text types
  plainly. No form feed: the Shell shows nothing new until the intro screen closes. Combines only with `BLACK` and `COLOUR`.
- `BLACK`: black Shell background with a light text pen (console pen sequences, no palette change), then clears. The Shell
  stays black after SuperType ends, until it is reset (`Echo "*Ec"`) or a new Shell is opened.
- `PRINTER`: a dot matrix printer prints the page line by line.
- `FALLINGROWS`: the pixel rows of the page fall from above the window into place. Not together with `PRINTER`.
- `CARRIERS`: seven hardware sprites carry enlarged letters of the text to their places.
- `SCANNER`: laser beams scan the text in.
- `RASTERBARS`: copper bars on a black background behind the text.
- `COPPERLETTERS`: copper bars that show only inside the typed letters.
- `EAT`: an Amiga disk loader opening, with flashing border colours, eats the old text before the new text appears.
- `BARRELROLL`: the page unrolls over a barrel. `WOBBLE`: the page wobbles into place.
- `SHATTER`: the old page breaks into pieces and the new one is built up.
- `VECTOR`: the title and first line fly in as a spinning cloud of dots.
- `COPPERLETTERS` and `RASTERBARS` run until a key or a mouse button is pressed. `ONCE` ends them with the text, as a
  script or a pipe does. `CLICK`: a text longer than one page waits for the left mouse
  button after every full page of `FALLINGROWS`.
- `MELT`: before the clear, the old Shell text is copied into an overlay plane; every character column then slides
  down out of the window at its own speed while the copper heats it to orange, and the new text types plainly.
  Skipped (plain clear) when the window is covered, on RTG screens and on interlace or deeper than 8-colour screens.
  Combines with the other modes except EAT and SHATTER: the melt runs first.
- `BORDER=ON|OFF`: the UP-Term (vtcon) window's border while SuperType runs (vtcon's `/border`, as `UPTerm`
  sends it); the window's own border comes back at the end, Ctrl-C too. A plain CON: Shell ignores it.
- `REVEAL=<style>`: how the text appears, in place of the typist. It is separate from the effect modes: the rainbow,
  `RASTERBARS`, `COPPERLETTERS`, `BLACK`, `EAT` and `MELT` combine with every style. The text is shown a page at a
  time through the console (cursor position sequences only), so it works in any Shell or CON window, RTG included.
  Ctrl-C or Ctrl-D ends the show and prints the rest plainly. The modes with their own page or sprite show
  (`PRINTER`, `FALLINGROWS`, `CARRIERS`, `SCANNER`, `BARRELROLL`, `WOBBLE`, `SHATTER`, `VECTOR`, `CRACKTRO`, `SHOWREEL`)
  keep it and ignore `REVEAL`. Styles:
  - `TYPE`: a human typist with pauses and corrected typing errors (default)
  - `FAST`: typed at four characters a frame, no pauses
  - `TELETYPE`: a steady ten characters a second, like a 110 baud teletype
  - `INSTANT`: each page at once
  - `LINE`: one whole line after the other
  - `WORD`: one whole word after the other
  - `DECODE`: every character flickers through random glyphs, then settles, in reading order
  - `MATRIX`: random glyphs run down every column and settle into the text
  - `SCATTER`: the characters appear in random order
  - `WIPE`: a wipe from the left edge to the right over the whole page
  - `CENTER`: every line grows outwards from its middle
  - `CURTAIN`: the page closes in from both side edges to the middle
  - `RAIN`: the characters fall from the top of the page down to their places
  - `REVERSE`: typed backwards, from the last character to the first
  - `SPIRAL`: a spiral from the page corner inwards to the middle
  - `DIAGONAL`: a slanted wipe from the top left corner
  - `BLINDS`: odd lines fill from the left, even lines from the right
  - `RISE`: line by line from the bottom of the page upwards

  Chipset styles: the page lands hidden (the copper sets the text pen to the background colour on its scanlines),
  then the hardware shows it. They need a planar screen, a free user copper list and a text pen the copper can reach;
  without them the page appears at once. They switch `COLOUR=RAINBOW` off. Only the console's text pen is hidden:
  text in other pens shows when the page lands.
  - `FADE`: the copper fades the text in from the background colour, top lines first
  - `SCANLINE`: a white raster line runs down the page and leaves the text behind it
  - `VENETIAN`: every text row opens scanline by scanline like a blind
  - `WEAVE`: the even scanlines run down the page, then the odd ones run back up
  - `SHUTTER`: the page opens from its middle scanline outwards
  - `BEAM`: a copper wipe from the left edge to the right, 1/32 of the text width a frame, so 32 steps
  - `SLASH`: a slanted copper wipe, every scanline a little later than the one above
  - `ZIGZAG`: a copper wipe from the left on even rows and from the right on odd rows
  - `SLIDE`: the blitter slides the rows in, from the right and the left in turn (Kickstart 3.0 up, else `FADE`)
  - `TILES`: the blitter puts the page down tile by tile in random order (Kickstart 3.0 up, else `FADE`)
- `SHOWREEL`: the Show Reel, existing clips in a chain: `MELT` tears the old text down, `VECTOR` flies the heading in,
  then `COPPERLETTERS` types the body. Combines only with `BLACK` and `COLOUR` (switched off, as for `VECTOR`). Each clip
  falls back as it does on its own (a skipped melt clears plainly, no overlay types plainly).
- Ctrl-C aborts (colour restored, returns WARN). Ctrl-D prints the rest of the text at once.
- A second `SuperType SPEED=<n>` or `SuperType QUIT` with no file changes or stops the running copy (port `SuperType`).
  A second copy that types while one runs types without colour.
- `ENV:SuperType` holds default arguments in the same template, for example `SPEED=150`. The command line wins.
- Tags: a first line of `@supertype` (or the `SCRIPT` switch) turns on `@{...}` tags. The tags are never printed.
  This version honours `@{pause <ms>}` only; every other tag is parsed and dropped.

## Limits

- **RTG screens have no copper.** On RTG deeper than 8 bits (with cybergraphics.library) the rainbow is painted in
  software: the text pixels of the typed rows get their scanline's colour from the same wheel. The console scrolls and
  redraws its own text, so scrolled text is repainted where it lands and redrawn text shows plain until the next frame
  (every second frame). 8-bit RTG, and BLACK on any RTG screen, stay a plain typewriter; so does a planar text pen
  above 31.
- Happy Cursor's rainbow also uses the screen's user copper list. SuperType switches it off through Happy Cursor's
  public port while it types, and switches it back on after.
- 50 Hz and 60 Hz screens type at their frame rate (60 Hz is 20% faster).
- Not in this version: the other tags, ENV presets by name, `LIST`, Ctrl-E pause.

## Pictures

    SuperType <file.iff> PICTURE [COLOUR=NONE] [BACKGROUND]

- A `FROM` file that is an IFF ILBM picture is drawn into the Shell window instead of typed. `PICTURE` makes a file
  that is not an ILBM an error ("not an ILBM picture"). Size up to the supported width, 1 to 8 planes, uncompressed
  or ByteRun1. Every plane is ORed into one mask: any colour but 0 is a set pixel.
- Colour tables: one plane with an `STPC` chunk (strip colour), one or two planes with a `PCHG` chunk (uncompressed
  12-bit changes from line 0, 32-bit changes not supported). A picture with more than 2 planes, or a chunk that does
  not check out, keeps the stock pens; the command says `SuperType: colour table refused, stock pens: <reason>`.
- A 2-plane picture is blitted with its pixel value as the pen number (stock pens). A 1-plane picture is one colour:
  the Shell's text pen.
- Make pictures with `tools/picture_convert.py` in the screen's mode (`--mode hires` for a 640-wide Workbench). A
  `--mode lores` STPC picture on a hires screen has strips too narrow for the copper and shows in stock pens.
- `COLOUR=NONE`: stock pens only, the colour chunk is not read.
- `BACKGROUND`: also shows the picture's colour 0 behind the picture, through the colour list below.
- While the picture stays in the window, a follower watches it. It puts the `PCHG` colours on the screen through the
  user copper list, takes them off at once when the window is covered, moved or scrolled, and puts them back after
  0.6 s of quiet. The picture then shows in its stock pens in between.
- Colour is refused, with stock pens and a message, when:
  - the screen is RTG: `SuperType: no follower on an RTG screen`
  - chip memory is low (a `PCHG` table needs 60 KB free): `SuperType: low chip memory for colour, stock pens, the picture is not tracked`
  - the picture was not blitted as 2 planes (a 1-plane picture, or a window with 1 plane): `SuperType: picture colour needs a 2-plane blit, stock pens`
  - the shared copper registry has no free slot (or another version holds it): `SuperType: copper colour is used by another program, stock pens`. A program that puts its own copper list on the screen (Happy Cursor RAINBOW) is waited for: the picture's colours come back when it removes its list
  - `SuperType: no memory for the colour table, stock pens` or `SuperType: no memory for the colour list, stock pens`

## Text export

- `TO <file>` with a picture writes the picture as text. On Kickstart 2.x and 3.x it writes a glyph file: one
  topaz glyph per 8x8 cell, chosen to match the picture, drawn with pens and inverse only (no cursor offsets). On
  Kickstart 1.3 it writes the exact layered file, which needs offsets that the 2.x/3.x console does not keep.
- **A file made on Kickstart 1.3 shows wrong when typed on Kickstart 2.x or 3.x**, because the 3.x console keeps only
  a character map and redraws it over the layers. Make the file on the machine that will show it.
- A glyph file needs a window font that is 8 pixels wide. With another font, SuperType falls back to the old layered
  stream. It then prints `SuperType: TO uses this machine's font table`.
- No memory for the glyph tables: `SuperType: no memory for the picture text`, returns FAIL.

## Known issues

- `MELT`: the border can flash in wrong colours while the old text melts.
- `KEEP=ON`: the last typed row can lose its rainbow when SuperType ends.
- On a 68000 without fast memory the picture effects show few pictures a second. They keep their length by skipping
  steps; `CARRIERS` and `CRACKTRO` run longer instead.
- `SHATTER` and `VECTOR` need memory for a second hidden picture. With too little chip memory they can flicker.
- `CARRIERS`: one report of several empty prompts after the effect ended (rig, AGA). Seen once, not reproduced in
  11 test runs. Probably keys pressed or held during the effect, which the Shell reads afterwards as Return.
- Kickstart 1.3: an earlier report of the Shell's left border being cleared during `PRINTER`. Not reproduced after
  later fixes.

## Build

The build needs vbcc, vasm, vlink and a checkout of [UP-Term](https://github.com/spotUP/UP-Term) next to this one
(`../UP-Term`). UP-Term holds `handler/upcmd.h` and the NDK 3.2 headers. In the UP-Term checkout, write the vbcc
configuration once (set `VBCC_PREFIX` when vbcc is not installed with Homebrew):

    make build/vbcc-aos68k.cfg

Then, in this directory:

    make SuperType            # vbcc + vlink
    sh pack.sh . OUT.lha      # the release archive

With UP-Term somewhere else, give the three paths:

    make SuperType NDK=<UP-Term>/vendor/ndk-3.2r4-Include_H CFG=<UP-Term>/build/vbcc-aos68k.cfg VTCON=<UP-Term>

## Credits

The laser colour code (`laser.c`, used by the copper bars and the copper letters) comes from the Up Rough demo system.
Its OR-bars, colour bars combined on each scanline so that overlaps go white, are by Model/Thamoz.

## Licence

MIT, see `LICENSE`.
