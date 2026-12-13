/* the picture stream before the phase passes (d34136c), kept as the reference the host test compares against */
static void picStreamOld(const struct Pic *p, const struct PicFont *pf, WORD x0, WORD y0, void (*put)(UBYTE))
{
    const UBYTE *row = p->mask;
    WORD cells = (WORD)((p->w + 3) >> 2), c, y, k, inv = 0, glyphs, lastNeed;
    UWORD t, r;
    out = put;
    for (c = 0; c < cells; c++) last[c] = -32000;
    out(0x9b); out('0'); out(' '); out('p');   /* cursor off */
    csi(0, 'm'); out(12); csi(x0, 'x');          /* plain, clear the window, left offset */
    for (y = 0; y < (WORD)p->h; y++, row += p->bpr) {
        lastNeed = -1; glyphs = 1;
        for (c = 0; c < cells; c++) {
            UBYTE nb = (UBYTE)(c & 1 ? row[c >> 1] & 15 : row[c >> 1] >> 4);
            need[c] = (UBYTE)(shows(pf, c, y) != dbl[nb]);
            if (need[c]) { lastNeed = c; if (!pf->ch[nb]) glyphs = 0; }
        }
        csi(y0 + y, 'y'); out('\r');
        if (lastNeed < 0) continue;
        if (glyphs) {
            for (c = 0; c <= lastNeed; c++) {
                UBYTE nb = (UBYTE)(c & 1 ? row[c >> 1] & 15 : row[c >> 1] >> 4);
                WORD iv = (WORD)((pf->inv >> nb) & 1);
                for (k = c; k <= lastNeed && !need[k]; k++) ;
                if (k - c >= 3) { csi(k - c, 'C'); c = k - 1; continue; }   /* a skipped run */
                if (iv != inv) { csi(iv ? 7 : 0, 'm'); inv = iv; }
                out(pf->ch[nb]);
                last[c] = y; kind[c] = nb;
            }
            continue;
        }
        /* spaces method: clear the band, then set-pixel runs as inverse spaces; a normal space after each run
           clears the spill of its last space. Every band column is uniform afterwards */
        if (inv) { csi(0, 'm'); inv = 0; }
        csi(-1, 'K');
        for (t = 0; t < p->w; ) {
            UWORD a, xs, xe;
            for (; t < p->w && !(row[t >> 3] & (0x80 >> (t & 7))); t++) ;
            if (t >= p->w) break;
            a = t;
            for (; t < p->w && (row[t >> 3] & (0x80 >> (t & 7))); t++) ;
            xs = (UWORD)(a << 1); xe = (UWORD)(t << 1);
            csi((WORD)(x0 + xs), 'x'); out('\r'); csi(7, 'm');
            for (r = xs; r < xe; r += (UWORD)pf->cw) out(' ');
            csi(0, 'm'); csi((WORD)(x0 + xe), 'x'); out('\r'); out(' ');
        }
        csi(x0, 'x');
        for (c = 0; c < cells; c++) {
            last[c] = y; kind[c] = 16;
            pat[c] = dbl[c & 1 ? row[c >> 1] & 15 : row[c >> 1] >> 4];
        }
    }
    if (inv) csi(0, 'm');
    csi(y0 + (WORD)p->h, 'y'); out('\r'); csi(-1, 'K');   /* the glyph rows hanging below the last picture row */
    for (r = 1, t = 0; t < p->h; t += (UWORD)pf->ys) r++;
    csi(-1, 'y'); csi(-1, 'x'); csi(0, 'm'); csi((WORD)r, 'H');
    out(0x9b); out(' '); out('p');               /* cursor on */
}
