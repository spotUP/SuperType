# Changelog

## v1.0.1 - 2026-12-14

- CARRIERS: one copper band per text row instead of per line, so the effect runs faster on an A500.
- BARRELROLL, MELT and WOBBLE update the overlay in place: more frames per second on slow machines.
- Effects on 8-plane (256-colour) screens: the screen is cleared before the effect starts, no pixels or colours are left
  behind afterwards, and the overlay colours match the text exactly.
- SCANNER works on 6- to 8-plane screens and on interlaced screens (the beam and mask were missing or offset).
- SHATTER: every piece leaves the screen before the text returns, also on interlaced screens.
- Ctrl-C restores the text colours.
- CARRIERS runs in UP-Term windows on 8-plane screens (it typed plain text before).
- VECTOR: the page no longer flattens into one horizontal line during the turn, and no black lines or gaps show while it turns.

## v1.0 - 2026-12-12

First release.

- Types text files into the Shell like a human typist, with a copper rainbow on the typed rows that stays after exit.
- Effects: PRINTER, FALLINGROWS, CARRIERS, SCANNER, RASTERBARS, COPPERLETTERS, EAT, BARRELROLL, WOBBLE, MELT, SHATTER,
  VECTOR, CRACKTRO and SHOWREEL.
- REVEAL: 28 styles for how the text appears.
- PICTURE: IFF ILBM pictures in the Shell window, with per-line colours, and export as Shell text.
- Runs on Kickstart 1.3 and later. Copper effects need a chipset screen; graphics card screens get the plain typist.
