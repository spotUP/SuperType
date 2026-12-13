#!/usr/bin/env python3
"""m3export3x.py -- candidate Kickstart 3.x encodings for the picture Type export (plan M3, row SUPERTYPE-M3-EXPORT-3X).

The 3.x console (CONU_SNIPMAP) keeps a character map: one glyph, fg pen, bg pen and style per cell, and redraws the
whole map at the new pixel offset on every CSI x / CSI y. So an export that must survive `Type` on 3.x may only use
what the map holds: no CSI x, no CSI y, every pixel comes from a cell. Each candidate here writes such a stream:
  cells  one coloured space per 8x8 cell, the cell set when half or more of its screen pixels are set
  glyph  per cell the topaz 8 glyph (plain or inverse, SGR 7) closest to the cell's 8x8 screen pixels
  glyphu glyph plus the underline style (SGR 4) as a ninth row pattern: more shapes, one more style to trust
The picture is the M3 test picture (tools/m3pic.mask), one picture pixel = 2x1 screen pixels as picStream draws it.
The font is read from the Kickstart ROM the rig boots (never stored here: the ROM is not ours to publish).

  m3export3x.py OUTDIR             writes <cand>.txt (the export) and <cand>.expect (the window pixels it must give)
  m3export3x.py --check GRAB.png CAND.expect   grab of the window after `Type`: PASS when some origin gives 0 diffs
  m3export3x.py --selftest
"""
import os, struct, sys, tempfile
VTCON = os.environ.get('VTCON') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'UP-Term', 'vtcon')   # sibling checkout of UP-Term
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m3pic

CSI = 0x9b
SX, SY = 2, 1   # screen pixels per picture pixel, as picStream


def kick():
    try:
        sys.path.insert(0, os.path.join(VTCON, 'tools/rig')); import paths
        return str(paths.KICKSTART)
    except Exception:
        return os.path.join(VTCON, '..', 'roms', 'kick40068-a1200.rom')


def topaz8(rom):
    """{char: [8 row bytes]} for the ROM's topaz 8 (fixed 8x8), chars 32..126 and 160..255 (127..159: DEL, C1, CSI)"""
    r = open(rom, 'rb').read(); base = 0x1000000 - len(r)
    name = base + r.index(b'topaz.font\0')
    for m in range(0, len(r) - 4, 2):
        if struct.unpack('>I', r[m:m + 4])[0] != name:
            continue
        t = m - 10   # ln_Name sits at offset 10 of the TextFont
        ys, _, _, xs, bl, _, _, lo, hi, cd, mod, cl = struct.unpack('>HBBHHHHBBIHI', r[t + 20:t + 44])
        if (ys, xs) != (8, 8):
            continue
        g = {}
        for c in list(range(32, 127)) + list(range(160, 256)):
            if not lo <= c <= hi:
                continue
            off, w = struct.unpack('>HH', r[cl - base + 4 * (c - lo):cl - base + 4 * (c - lo) + 4])
            if w != 8:
                continue
            rows = []
            for y in range(8):
                b = cd - base + y * mod
                bits = int.from_bytes(r[b + (off >> 3):b + (off >> 3) + 2], 'big')
                rows.append((bits >> (8 - (off & 7))) & 0xff)
            g[c] = rows
        return g, bl
    raise SystemExit('no topaz 8 TextFont in %s' % rom)


def screen(M):
    """picture mask -> screen bitmap (2x1 doubling), padded to whole 8x8 cells"""
    h, w = len(M) * SY, len(M[0]) * SX
    H, W = (h + 7) & ~7, (w + 7) & ~7
    S = [[0] * W for _ in range(H)]
    for y in range(h):
        for x in range(w):
            S[y][x] = M[y // SY][x // SX]
    return S


def cellrows(S, cy, cx):
    return [sum(S[cy * 8 + y][cx * 8 + x] << (7 - x) for x in range(8)) for y in range(8)]


def shapes(font, bl, mode):
    """[(rows, char, inverse, underline)]: what one cell can show in this mode"""
    if mode == 'cells':
        return [([0] * 8, 32, 0, 0), ([255] * 8, 32, 1, 0)]
    out = []
    for c, rows in font.items():
        for ul in ((0, 1) if mode == 'glyphu' else (0,)):
            rr = list(rows)
            if ul and bl + 1 < 8:
                rr[bl + 1] = 255   # shortcut: underline modelled as a full row at baseline+1; the rig proves it or drops glyphu
            for inv in (0, 1):
                out.append(([v ^ 255 for v in rr] if inv else rr, c, inv, ul))
    return out


def pop(v):
    return bin(v).count('1')


def encode(M, font, bl, mode):
    """-> (stream bytes, expected screen bitmap, pixel errors against the picture)"""
    S = screen(M)
    rows, cols = len(S) // 8, len(S[0]) // 8
    sh = shapes(font, bl, mode)
    best = {}
    out = bytearray([CSI]) + b'0 p' + bytes([CSI]) + b'0m' + b'\x0c'   # cursor off, plain, clear the window and home
    E = [[0] * len(S[0]) for _ in range(len(S))]
    err = 0
    inv = ul = 0
    for cy in range(rows):
        line = []
        for cx in range(cols):
            want = tuple(cellrows(S, cy, cx))
            if mode == 'cells':
                k = sum(map(pop, want)); pick = sh[1] if 2 * k >= 64 else sh[0]
            else:
                if want not in best:
                    best[want] = min(sh, key=lambda s: (sum(pop(a ^ b) for a, b in zip(s[0], want)), s[1] == 32 and 0 or 1, s[2], s[3]))
                pick = best[want]
            line.append(pick)
            err += sum(pop(a ^ b) for a, b in zip(pick[0], want))
            for y in range(8):
                for x in range(8):
                    E[cy * 8 + y][cx * 8 + x] = (pick[0][y] >> (7 - x)) & 1
        while line and line[-1][0] == [0] * 8 and not line[-1][2]:
            line.pop()   # trailing background cells: the clear already shows them
        for _, c, i, u in line:
            if (i, u) != (inv, ul):
                p = ';'.join(['0'] + (['7'] if i else []) + (['4'] if u else []))
                out += bytes([CSI]) + p.encode() + b'm'; inv, ul = i, u
            out.append(c)
        if inv or ul:
            out += bytes([CSI]) + b'0m'; inv = ul = 0   # no style on the newline
        out += b'\n'
    out += bytes([CSI]) + b' p'   # cursor on; the prompt lands on the line below the picture
    return bytes(out), E, err


def render(stream, font, bl, H, W):
    """3.x console model: a character map, no pixel offsets. Refuses CSI x / CSI y (the 3.x invariant)."""
    cells = {}
    i = x = y = 0; inv = ul = 0
    while i < len(stream):
        b = stream[i]; i += 1
        if b == CSI:
            j = i
            while not (0x40 <= stream[j] <= 0x7e): j += 1
            par, fin = stream[i:j].decode(), chr(stream[j]); i = j + 1
            assert fin not in 'xy', 'pixel offset in a 3.x export'
            if fin == 'm':
                for v in (par or '0').split(';'):
                    v = int(v or 0)
                    if v == 0: inv = ul = 0
                    elif v == 7: inv = 1
                    elif v == 4: ul = 1
        elif b == 12: cells.clear(); x = y = 0
        elif b == 10: x = 0; y += 1
        else: cells[(y, x)] = (b, inv, ul); x += 1
    P = [[0] * W for _ in range(H)]
    for (cy, cx), (c, iv, u) in cells.items():
        rows = list(font[c])
        if u: rows[bl + 1] = 255
        for yy in range(8):
            for xx in range(8):
                if cy * 8 + yy < H and cx * 8 + xx < W:
                    P[cy * 8 + yy][cx * 8 + xx] = ((rows[yy] >> (7 - xx)) & 1) ^ iv
    return P


def save_expect(path, E):
    open(path, 'w').write('\n'.join(''.join('#' if v else '.' for v in r) for r in E) + '\n')


def check(grab, expect):
    """grab: PIL RGB of the window inner box. Tries both commonest colours as background and every origin up to
    32 px in; PASS when one gives 0 differing pixels over the expected bitmap."""
    from collections import Counter
    E = [[c == '#' for c in l] for l in open(expect).read().split('\n') if l]
    w, h = grab.size; px = grab.load()
    top = [c for c, _ in Counter(px[x, y] for y in range(h) for x in range(w)).most_common(2)]
    bestd = None
    for bg, fg in ((top[0], top[1]), (top[1], top[0])):
        B = [[px[x, y] != bg for x in range(w)] for y in range(h)]
        for oy in range(0, min(33, h - len(E) + 1)):
            for ox in range(0, min(33, w - len(E[0]) + 1)):
                d = 0
                for y, r in enumerate(E):
                    br = B[oy + y]
                    d += sum(1 for x, v in enumerate(r) if br[ox + x] != v)
                    if bestd and d >= bestd[0]: break
                if bestd is None or d < bestd[0]: bestd = (d, ox, oy, fg)
    d, ox, oy, fg = bestd
    return d == 0, 'origin %d,%d fg %s: %d of %d pixels differ' % (ox, oy, fg, d, len(E) * len(E[0]))


def selftest(font, bl):
    assert len(font) > 180 and all(len(r) == 8 for r in font.values()), len(font)
    assert font[32] == [0] * 8 and font[ord('_')][bl + 1] == 0xfe and font[ord('A')] != [0] * 8   # space, underscore, A
    # a picture of whole 8x8 cells (4x8 picture pixels) comes out exact in every mode, and renders as encoded
    M = [[1 if (x // 4 + y // 8) % 2 else 0 for x in range(16)] for y in range(16)]
    for mode in ('cells', 'glyph', 'glyphu'):
        s, E, err = encode(M, font, bl, mode)
        assert err == 0 and E == screen(M), (mode, err)
        assert render(s, font, bl, len(E), len(E[0])) == E, mode
    # the test picture: every mode renders exactly what it expects, and glyph never loses to cells
    M = m3pic.mask(); errs = {}
    for mode in ('cells', 'glyph', 'glyphu'):
        s, E, errs[mode] = encode(M, font, bl, mode)
        assert render(s, font, bl, len(E), len(E[0])) == E, mode   # render() also refuses CSI x / CSI y
    assert errs['glyphu'] <= errs['glyph'] <= errs['cells'], errs
    try:   # check() on a synthetic grab: the expect pasted at 4,11 into a grey box
        from PIL import Image
        _, E, _ = encode(M, font, bl, 'glyph'); fd, p = tempfile.mkstemp('.expect'); os.close(fd)
        save_expect(p, E); im = Image.new('RGB', (len(E[0]) + 40, len(E) + 40), (170, 170, 170))
        for y, r in enumerate(E):
            for x, v in enumerate(r):
                if v: im.putpixel((x + 4, y + 11), (0, 0, 0))
        ok, d = check(im, p); os.unlink(p); assert ok and 'origin 4,11' in d, d
        im.putpixel((5, 12), (0, 0, 0) if not E[1][1] else (170, 170, 170))
        save_expect(p, E); ok, d = check(im, p); os.unlink(p); assert not ok, d
    except ImportError:
        print('[INFO] no PIL: check() not tested')
    print('[OK] selftest', errs)


def main():
    a = sys.argv[1:]
    rom = os.environ.get('UPTERM_ROM') or kick()
    if a[:1] == ['--check']:
        from PIL import Image
        ok, d = check(Image.open(a[1]).convert('RGB'), a[2])
        print('[%s] %s' % ('PASS' if ok else 'FAIL', d)); sys.exit(0 if ok else 1)
    font, bl = topaz8(rom)
    if a[:1] == ['--selftest']:
        return selftest(font, bl)
    out = a[0] if a else '.'
    os.makedirs(out, exist_ok=True)
    M = m3pic.mask(); n = len(M) * len(M[0]) * SX * SY
    for mode in ('cells', 'glyph', 'glyphu'):
        s, E, err = encode(M, font, bl, mode)
        open(os.path.join(out, mode + '.txt'), 'wb').write(s)
        save_expect(os.path.join(out, mode + '.expect'), E)
        print('%-6s %5d bytes, %d x %d cells, %5d of %d screen pixels wrong (%.1f%%)'
              % (mode, len(s), len(E[0]) // 8, len(E) // 8, err, n, 100.0 * err / n))


if __name__ == '__main__':
    main()
