#!/usr/bin/env python3
"""Super Type picture plan, milestone M0: host sweep of hires colour modes.

Simulates what a 640x256 hires Shell picture can look like with the 4 Workbench
pens, and prices each mode against the source, so the copper experiment
(option D) can be accepted or dropped before any Amiga code exists.

Modes, all Floyd-Steinberg dithered on the host, pen 0 (paper) never changed:
  flat dN      N bitplanes, stock Workbench pens
  B dN kK      per-line palette: K pens set by the copper per scanline,
               the rest of the 2^N pens stay stock
  D sS         1 bitplane, S copper slots per line: one ink colour per
               (640/S) x 1 pixel strip, paper fixed
  D sS shift8  the same bitmap with the copper grid 8 pixels late (the WAIT
               resolution): what a mis-aligned picture looks like

Scores are mean absolute error per 8-bit channel against the source, colours
quantised to 12 bits first. `raw` is per pixel (the Up Rough
sliced_mode_score.py metric). `view` is after a blur of about one text cell
quarter (sigma 2 x 1 hires pixels) on both sides: per-pixel error punishes
every dither dot, so it cannot rank 1- and 2-plane dithers by itself.

Needs Pillow and numpy.

Usage: picture_sweep.py OUTDIR IMAGE...     writes previews and results.md
       picture_sweep.py --selftest
"""
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

W, H = 640, 256
# Workbench default pens 0..3 as 8-bit RGB.
STOCK = {
    'ks2': [(0xAA, 0xAA, 0xAA), (0, 0, 0), (0xFF, 0xFF, 0xFF), (0x66, 0x88, 0xBB)],
    'ks13': [(0, 0x55, 0xAA), (0xFF, 0xFF, 0xFF), (0, 0, 0x22), (0xFF, 0x88, 0)],
}


def to12(c, away=None):
    """Colour an OCS register can hold (4 bits per gun, nibble doubled): the
    nearest one, or with `away` the next one outward from that colour, so a
    dither between `away` and the result can still reach `c`."""
    n = np.asarray(c, float) / 17
    n = np.rint(n) if away is None else np.where(n * 17 > away, np.ceil(n), np.floor(n))
    return np.clip(n, 0, 15) * 17


def fs_dither(src, pal, segw):
    """The one quantiser. src (h,w,3); pal (h,nseg,K,3): the K colours valid on
    line y in segment x // segw. Returns pen indices (h,w)."""
    h, w, _ = src.shape
    idx = np.zeros((h, w), np.uint8)
    rows, pals = src.tolist(), pal.tolist()
    cur = [[0.0, 0.0, 0.0] for _ in range(w + 2)]  # error row, x offset 1
    for y in range(h):
        nxt = [[0.0, 0.0, 0.0] for _ in range(w + 2)]
        row, prow, out = rows[y], pals[y], []
        for x in range(w):
            s, e = row[x], cur[x + 1]
            t = [min(255.0, max(0.0, s[i] + e[i])) for i in (0, 1, 2)]
            cols = prow[x // segw]
            best, bd = 0, 1e18
            for k, c in enumerate(cols):
                d = (t[0] - c[0]) ** 2 + (t[1] - c[1]) ** 2 + (t[2] - c[2]) ** 2
                if d < bd:
                    best, bd = k, d
            out.append(best)
            c = cols[best]
            r, below, bl, br = cur[x + 2], nxt[x + 1], nxt[x], nxt[x + 2]
            for i in (0, 1, 2):
                q = (t[i] - c[i]) / 16
                r[i] += q * 7
                bl[i] += q * 3
                below[i] += q * 5
                br[i] += q
        idx[y] = out
        cur = nxt
    return idx


def flat_palette(pens):
    return np.broadcast_to(np.asarray(pens, float), (H, 1, len(pens), 3)).copy()


def line_palette(src, pens, free):
    """Option B: per line, pens 1..free are k-means centres of that line (paper
    and the remaining stock pens stay as fixed centres), seeded from the line
    above. An empty cluster restarts on the worst-served pixel."""
    pens = np.asarray(pens, float)
    pal = np.empty((H, 1, len(pens), 3))
    cen = pens.copy()
    cen[1:1 + free] = pens[0]
    for y in range(H):
        pix = src[y]
        for _ in range(6):
            d = ((pix[:, None] - cen[None]) ** 2).sum(2)
            lab = d.argmin(1)
            for j in range(1, 1 + free):
                m = pix[lab == j]
                cen[j] = m.mean(0) if len(m) else pix[d.min(1).argmax()]
        cen[1:1 + free] = to12(cen[1:1 + free], pens[0])
        pal[y, 0] = cen
    return pal


def strip_palette(src, paper, slots):
    """Option D: per strip the ink lies on the ray from the paper through the
    strip's mean colour, as far out as the strip's own pixels reach, clipped
    to the gamut."""
    paper = np.asarray(paper, float)
    seg = src.reshape(H, slots, W // slots, 3) - paper
    mean = seg.mean(2)
    n = np.linalg.norm(mean, axis=2)
    u = mean / np.maximum(n, 1e-6)[..., None]
    reach = np.maximum((seg * u[:, :, None]).sum(3).max(2), n)
    with np.errstate(divide='ignore', invalid='ignore'):
        lim = np.where(u > 0, (255 - paper) / u,
                       np.where(u < 0, -paper / u, np.inf)).min(2)
    ink = to12(paper + u * np.minimum(reach, lim)[..., None], paper)
    return np.stack([np.broadcast_to(paper, ink.shape), ink], axis=2)


def render(idx, pal, segw, shift=0, edge=None):
    """Pen indices to RGB. shift moves the palette grid right by that many
    pixels; the uncovered left edge shows the `edge` (stock) pens."""
    seg = (np.arange(W) - shift) // segw
    p = pal[:, np.clip(seg, 0, None)]
    if shift:
        p[:, :shift] = np.asarray(edge, float)[:pal.shape[2]]
    return p[np.arange(H)[:, None], np.arange(W)[None], idx]


def blur(a):
    img = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
    return np.asarray(img.filter(ImageFilter.GaussianBlur((2, 1))), float)


def score(src, got):
    return (float(np.abs(src - got).mean()),
            float(np.abs(blur(src) - blur(got)).mean()))


def load(path, paper):
    """shortcut: stretches any input to 640x256 (right for 4:3 sources such as
    320x256); add cropping/letterbox when the real converter is built (M3)."""
    img = Image.open(path).convert('RGBA')
    back = Image.new('RGBA', img.size, tuple(paper) + (255,))
    img = Image.alpha_composite(back, img).convert('RGB')
    return np.asarray(img.resize((W, H), Image.BICUBIC), float)


def sweep(src, pens):
    """Yields (mode name, rendered RGB) for every M0 mode."""
    jobs = [('flat d1', flat_palette(pens[:2]), W),
            ('flat d2', flat_palette(pens), W),
            ('B d1 k1', line_palette(src, pens[:2], 1), W)]
    jobs += [(f'B d2 k{k}', line_palette(src, pens, k), W) for k in (1, 2, 3)]
    jobs += [(f'D s{s}', strip_palette(src, pens[0], s), W // s)
             for s in (10, 20, 40)]
    for name, pal, segw in jobs:
        idx = fs_dither(src, pal, segw)
        yield name, render(idx, pal, segw)
        if name[0] == 'D':
            yield name + ' shift8', render(idx, pal, segw, 8, pens)


def selftest():
    assert to12([0x80, 0, 255]).tolist() == [0x88, 0, 255]
    assert to12([0xD3, 0x12, 0xAA], away=0xAA).tolist() == [0xDD, 0x11, 0xAA]
    bw = flat_palette([(0, 0, 0), (255, 255, 255)])[:8]
    # A colour that is in the palette is reproduced exactly.
    assert fs_dither(np.full((8, 64, 3), 255.0), bw, 64).min() == 1
    assert fs_dither(np.zeros((8, 64, 3)), bw, 64).max() == 0
    # Mid grey between two pens dithers to half coverage.
    cover = fs_dither(np.full((8, 64, 3), 127.5), bw, 64).mean()
    assert abs(cover - 0.5) < 0.02, cover
    # Per-segment palettes: each pixel is matched against its own segment only.
    pal = np.zeros((8, 2, 2, 3))
    pal[:, 0, 1] = (255, 0, 0)
    pal[:, 1, 0] = (0, 0, 255)
    idx = fs_dither(np.tile([[[255.0, 0, 0]] * 32 + [[0, 0, 255.0]] * 32], (8, 1, 1)),
                    pal, 32)
    assert idx[:, :32].min() == 1 and idx[:, 32:].max() == 0
    print('selftest ok')


def main():
    if sys.argv[1:] == ['--selftest']:
        return selftest()
    out, images = sys.argv[1], sys.argv[2:]
    lines = ['| image | pens | mode | raw | view |', '|---|---|---|---|---|']
    gate = []
    for path in images:
        name = os.path.splitext(os.path.basename(path))[0]
        for kick, pens in STOCK.items():
            src = load(path, pens[0])
            res = {}
            for mode, got in sweep(src, pens):
                res[mode] = score(src, got)
                lines.append(f'| {name} | {kick} | {mode} | '
                             f'{res[mode][0]:.2f} | {res[mode][1]:.2f} |')
                # Doubled lines: hires pixels are twice as tall as wide.
                Image.fromarray(got.astype(np.uint8)).resize(
                    (W, H * 2), Image.NEAREST).save(os.path.join(
                        out, f'{name}_{kick}_{mode.replace(" ", "_")}.png'))
                print(lines[-1], flush=True)
            b, d, ds = res['B d2 k3'], res['D s40'], res['D s40 shift8']
            for i, metric in enumerate(('raw', 'view')):
                gate.append(
                    f'- {name} {kick} {metric}: B d2 k3 {b[i]:.2f}, D s40 {d[i]:.2f} '
                    f'({(d[i] - b[i]) / b[i] * 100:+.1f}%), shift8 {ds[i]:.2f} '
                    f'({(ds[i] - b[i]) / b[i] * 100:+.1f}%). '
                    f'H1 {"PASS" if d[i] <= 0.9 * b[i] else "FAIL"}, '
                    f'H2 {"PASS" if ds[i] < b[i] else "FAIL"}')
    text = '\n'.join(['# Super Type M0 host sweep', '', *lines, '',
                      '## Gate (H1: D s40 at least 10% below B d2 k3; '
                      'H2: D s40 shift8 below B d2 k3)', '', *gate, ''])
    open(os.path.join(out, 'results.md'), 'w').write(text)
    print('\n'.join(gate))


if __name__ == '__main__':
    main()
