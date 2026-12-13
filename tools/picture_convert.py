#!/usr/bin/env python3
"""PNG to the ILBM Super Type's picture mode reads (plan 11.4, P3).

Writes FORM ILBM: BMHD, CMAP (stock pens), CAMG, then the colour chunk, then STPS, then BODY (raw, uncompressed):
  --method B  2 planes, PCHG chunk (standard, uncompressed, 12-bit): per-line pen changes
  --method D  1 plane, STPC chunk v1 (private): one 12-bit ink word per strip per line
  --method C  (default) 2 planes, STPC chunk v2 (private): all 4 pens per line from a copper run plus per-strip changes;
              picks C1 (pens 0-2 per line, pen 3 per strip) or C2 (pens 0-1 per line, pens 2-3 per 2-strip span,
              staggered) by the lower view error. For 4-colour (2-plane) screens; replaces D there.
STPS (private, W218): the same picture as 8 planes and a 256-colour median-cut palette, undithered; a 256-colour
screen shows it with obtained pens (method S, dithered on the Amiga) instead of the copper picture above.
Byte layouts: docs/picture-chunks.md. Quantiser, palette and score code are picture_sweep.py's
(imported, not copied); its module globals W and H are set per mode before each call.

Usage: picture_convert.py IN.png --out OUT.iff [--preview P.png] [--method B|C|D] [--dither NONE|FS|BAYER2]
                          [--mode hires|hires-laced|lores] [--pens ks2|ks13] [--k 1..3] [--slots N] [--fit contain|stretch]
       picture_convert.py --selftest
--mode must match the screen the picture is shown on: a lores D picture has 8-pixel strips, which a hires screen
shows 8 hires pixels wide, below one copper MOVE (16), so SuperType refuses its colour ("strip colour needs ...").
The picture is always the full mode size: frame a photo for the Shell window in IN.png and use --fit stretch.
"""
import os
import struct
import subprocess
import sys

try:
    import numpy as np
    from PIL import Image
except ImportError:  # shortcut: the default python3 here has neither; re-run under one that has both
    for py in ('/usr/local/bin/python3', '/opt/homebrew/bin/python3.12', '/usr/bin/python3'):
        if os.path.exists(py) and py != sys.executable and \
                subprocess.call([py, '-c', 'import numpy, PIL'], stderr=subprocess.DEVNULL) == 0:
            os.execv(py, [py] + sys.argv)
    sys.exit('picture_convert.py needs numpy and Pillow')

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import picture_sweep as ps  # noqa: E402

# name: (width, height, xAspect, yAspect, CAMG)  hires 0x8000, lace 0x4
MODES = {'hires': (640, 256, 5, 11, 0x8000), 'hires-laced': (640, 512, 10, 11, 0x8004), 'lores': (320, 256, 10, 11, 0)}
BAYER4 = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], float)
STPC_HEAD = 16


def load(path, paper, w, h, xa, ya, fit):
    """Source as float RGB (h,w,3). contain keeps the picture's shape on screen given the pixel aspect xa:ya."""
    img = Image.open(path).convert('RGBA')
    img = Image.alpha_composite(Image.new('RGBA', img.size, tuple(int(c) for c in paper) + (255,)), img).convert('RGB')
    if fit == 'stretch':
        return np.asarray(img.resize((w, h), Image.BICUBIC), float)
    s = min(w * xa / img.width, h * ya / img.height)
    nw, nh = max(1, min(w, round(img.width * s / xa))), max(1, min(h, round(img.height * s / ya)))
    out = Image.new('RGB', (w, h), tuple(int(c) for c in paper))
    out.paste(img.resize((nw, nh), Image.BICUBIC), ((w - nw) // 2, (h - nh) // 2))
    return np.asarray(out, float)


def quantise(src, pal, segw, dither):
    """pen indices (h,w). FS is picture_sweep.fs_dither; NONE and BAYER2 pick the nearest palette colour, BAYER2 after a
    4x4 ordered bias whose dots are 2 pixels wide."""
    if dither == 'FS':
        return ps.fs_dither(src, pal, segw)
    h, w, _ = src.shape
    t = src
    if dither == 'BAYER2':
        bias = (BAYER4[np.arange(h)[:, None] % 4, (np.arange(w)[None] // 2) % 4] - 7.5) * 6.0
        t = src + bias[..., None]
    full = np.repeat(pal, segw, axis=1)                                # (h,w,K,3)
    return ((t[:, :, None] - full) ** 2).sum(3).argmin(2).astype(np.uint8)


def pchg(pal, base, free):
    """Standard PCHG, uncompressed, 12-bit. Changes are cumulative: line y lists pens 1..free whose colour differs from
    the state after line y-1 (state before line 0 is CMAP)."""
    h = pal.shape[0]
    state = [tuple(int(v) // 17 for v in c) for c in base]
    lines, total = {}, 0
    for y in range(h):
        ch = []
        for j in range(1, 1 + free):
            c = tuple(int(v) // 17 for v in pal[y, 0, j])
            if c != state[j]:
                ch.append((j << 12) | (c[0] << 8) | (c[1] << 4) | c[2])
                state[j] = c
        if ch:
            lines[y] = ch
            total += len(ch)
    mask = [0] * ((h + 31) // 32)
    for y in lines:
        mask[y // 32] |= 0x80000000 >> (y % 32)
    data = b''.join(struct.pack('>I', m) for m in mask)
    for y in sorted(lines):
        data += struct.pack('>BB', len(lines[y]), 0) + b''.join(struct.pack('>H', v) for v in lines[y])
    maxch = max([len(v) for v in lines.values()] or [0])
    # Compression 0, Flags 1 (12-bit), StartLine, LineCount, MinReg, MaxReg, MaxChanges, TotalChanges
    return struct.pack('>HHhHHHHI', 0, 1, 0, h, 1, free, maxch, total) + data


def stpc(pal, slots, segw):
    """Private STPC: 16-byte header, then lineCount*slots words 0x0RGB, line-major, left to right."""
    h = pal.shape[0]
    n = (pal[:, :, 1].astype(int) // 17)
    words = (n[..., 0] << 8) | (n[..., 1] << 4) | n[..., 2]
    return struct.pack('>HHHHHHHH', 1, 1, 0, h, slots, segw, 1, 0) + words.astype('>u2').tobytes()


# method C variants: (run pen mask, strip pen cycle). Strip MOVE k sets pen cyc[k % len(cyc)].
C_VARIANTS = {'C1': (0b0111, (3,)), 'C2': (0b1011, (2, 3))}


def c_palette(src, cyc, slots, iters=5):
    """Method C k-means (port of w171 study.py line_strip_pal, per-pen strip spans): pens not in cyc are line pens
    (seeded from the line above); pen cyc[i] holds one 12-bit colour per span of len(cyc) strips that starts at strip
    i (C2: pen 3's first span is strips -1..0, its strip-0 value comes from the line's run). Returns pal (h,slots,4,3)
    in strip units, which is exactly what the copper shows."""
    h, w, _ = src.shape
    u, n = w // slots, len(cyc)
    lines = [p for p in range(4) if p not in cyc]
    strip = np.arange(w) // u
    seg = [(strip + (n - i) % n) // n for i in range(n)]   # span index per pixel, per cycle pen
    nseg = [int(s.max()) + 1 for s in seg]
    pal = np.zeros((h, slots, 4, 3))
    prev = None
    lumw = np.array([0.3, 0.59, 0.11])
    for y in range(h):
        px = src[y]
        lum = px @ lumw
        L = prev.copy() if prev is not None else px[np.argsort(lum)[np.linspace(0, w - 1, len(lines)).astype(int)]]
        S = []
        for i in range(n):
            c = np.zeros((nseg[i], 3))
            for s in range(nseg[i]):
                sel = np.nonzero(seg[i] == s)[0]
                sp = px[sel]
                q = np.argsort(sp @ lumw)
                c[s] = sp[q[int((i + 0.5) / n * (len(sp) - 1))]] if n > 1 else sp.mean(0)
            S.append(c)
        for _ in range(iters):
            cand = np.concatenate([np.broadcast_to(L, (w, len(lines), 3))] + [S[i][seg[i]][:, None] for i in range(n)], 1)
            d = ((px[:, None] - cand) ** 2).sum(-1)
            lb = d.argmin(1)
            md = d[np.arange(w), lb]
            for j in range(len(lines)):
                m = lb == j
                if m.any():
                    L[j] = px[m].mean(0)
                else:
                    k = md.argmax(); L[j] = px[k]; md[k] = 0
            for i in range(n):
                m = lb == len(lines) + i
                cnt = np.bincount(seg[i][m], minlength=nseg[i])
                for ch in range(3):
                    tot = np.bincount(seg[i][m], px[m, ch], minlength=nseg[i])
                    S[i][cnt > 0, ch] = tot[cnt > 0] / cnt[cnt > 0]
                for s in np.nonzero(cnt == 0)[0]:  # unused span: its worst-served pixel
                    sel = np.nonzero(seg[i] == s)[0]
                    S[i][s] = px[sel[md[sel].argmax()]]
        prev = L.copy()
        q = lambda c: np.clip(np.rint(c / 17), 0, 15) * 17
        for j, p in enumerate(lines):
            pal[y, :, p] = q(L[j])
        for i, p in enumerate(cyc):
            pal[y, :, p] = q(S[i][seg[i][::u]])
        # W228: nearest rounding puts all four pens of a smooth strip on one or two 12-bit colours, so the strip's
        # own colour lies outside what the dither can mix and whole strips come out a step off (blocks in skies).
        # Re-round each pen, line pens first, to the cube corner that brings the strip means back inside the mix.
        mean = px.reshape(slots, u, 3).mean(1)
        for j, p in enumerate(lines):
            c = _corners(L[j])
            pal[y, :, p] = c[_pick(pal[y], p, c, mean, L[j])]
        for i, p in enumerate(cyc):
            first = seg[i][::u]
            for s in range(nseg[i]):
                ks = np.nonzero(first == s)[0]
                c = _corners(S[i][s])
                pal[y, ks, p] = c[_pick(pal[y, ks], p, c, mean[ks], S[i][s])]
    return pal


def _corners(c):
    """The 8 twelve-bit colours around c (floor or ceil per channel), as 0..255 values."""
    lo = np.clip(np.floor(c / 17), 0, 15)
    return np.clip(lo + np.array([[b >> 2 & 1, b >> 1 & 1, b & 1] for b in range(8)]), 0, 15) * 17


def _pick(P, p, cand, mean, cent):
    """Index of the candidate colour for pen p that leaves the strip means closest to the mix of the 4 pens.
    P (n,4,3) pens per strip, mean (n,3); ties go to the candidate nearest the centroid (the old rounding)."""
    T = np.repeat(P[None], len(cand), 0)
    T[:, :, p] = cand[:, None]
    return int((hull_d2(T, mean[None]).sum(1) + 1e-3 * ((cand - cent) ** 2).sum(1)).argmin())


def hull_d2(P, m, iters=40):
    """Squared distance from m (...,3) to the convex hull of P (...,K,3): Frank-Wolfe with exact line search."""
    x = P.mean(-2)
    for _ in range(iters):
        g = x - m
        v = np.take_along_axis(P, (P * g[..., None, :]).sum(-1).argmin(-1)[..., None, None], -2)[..., 0, :]
        d = v - x
        t = np.clip(-(g * d).sum(-1) / np.maximum((d * d).sum(-1), 1e-9), 0, 1)
        x = x + t[..., None] * d
    return ((x - m) ** 2).sum(-1)


def stpc2(pal, run, cyc, segw):
    """Private STPC version 2 (method C): 16-byte header, then per line the run words (pens in run, ascending) and
    one word per strip: strip k's word is pen cyc[k % n]'s colour from strip k on."""
    h, slots = pal.shape[:2]
    n = pal.astype(int) // 17
    words = (n[..., 0] << 8) | (n[..., 1] << 4) | n[..., 2]               # (h,slots,4)
    rp = [p for p in range(4) if run >> p & 1]
    cy = np.array([cyc[k % len(cyc)] for k in range(slots)])
    rows = np.concatenate([words[:, 0, rp], words[:, np.arange(slots), cy]], 1)
    cc = len(cyc) | sum(p << (4 + 4 * i) for i, p in enumerate(cyc))
    return struct.pack('>HHHHHHHH', 2, 1, 0, h, slots, segw, run, cc) + rows.astype('>u2').tobytes()


def chunk(tag, d):
    return tag + struct.pack('>I', len(d)) + d + (b'\0' if len(d) & 1 else b'')


def body(idx, planes):
    h, w = idx.shape
    bpr = (w + 15) // 16 * 2
    out = bytearray()
    for y in range(h):
        for p in range(planes):
            out += np.packbits(np.pad((idx[y] >> p) & 1, (0, bpr * 8 - w))).tobytes()
    return bytes(out)


def stps(src):
    """STPS payload: u16 version 1, planes 8, ncol, 0; ncol RGB bytes (padded even); raw interleaved rows."""
    q = Image.fromarray(np.clip(src, 0, 255).astype(np.uint8)).quantize(256, method=Image.Quantize.MEDIANCUT,
                                                                       dither=Image.Dither.NONE)
    idx = np.asarray(q, np.uint8)
    ncol = int(idx.max()) + 1
    pal = bytes(q.getpalette()[:ncol * 3])
    return struct.pack('>HHHH', 1, 8, ncol, 0) + pal + (b'\0' if len(pal) & 1 else b'') + body(idx, 8), idx, pal


def convert(src_path, method='B', dither='FS', mode='hires', pens='ks2', k=3, slots=40, fit='contain'):
    """Returns dict: iff bytes, preview RGB array, scores, plus idx/pal for checks."""
    w, h, xa, ya, camg = MODES[mode]
    ps.W, ps.H = w, h
    stock = ps.STOCK[pens]
    src = load(src_path, stock[0], w, h, xa, ya, fit) if isinstance(src_path, str) else src_path
    planes = 1 if method == 'D' else 2
    base = stock[:1 << planes]
    variant = None
    if method == 'C':
        assert w % slots == 0, 'slots must divide the picture width %d' % w
        segw, best = w // slots, None
        for name, (run, cyc) in sorted(C_VARIANTS.items()):
            pal = c_palette(src, cyc, slots)
            idx = quantise(src, pal, segw, dither)
            sc = ps.score(src, ps.render(idx, pal, segw))
            if best is None or sc[1] < best[0][1]:
                best = (sc, name, run, cyc, pal)
        _, variant, run, cyc, pal = best
        extra = chunk(b'STPC', stpc2(pal, run, cyc, segw))
    elif method == 'B':
        pal, segw = ps.line_palette(src, stock, k), w
    else:
        assert w % slots == 0, 'slots must divide the picture width %d' % w
        segw = w // slots
        pal = ps.strip_palette(src, stock[0], slots)
        extra = chunk(b'STPC', stpc(pal, slots, segw))
    if method == 'B':
        extra = chunk(b'PCHG', pchg(pal, base, k))
    idx = quantise(src, pal, segw, dither)
    got = ps.render(idx, pal, segw)
    deep, didx, dpal = stps(src)
    form = b'ILBM' + chunk(b'BMHD', struct.pack('>HHhhBBBBHBBhh', w, h, 0, 0, planes, 0, 0, 0, 0, xa, ya, w, h)) \
        + chunk(b'CMAP', bytes(int(v) for c in base for v in c)) + chunk(b'CAMG', struct.pack('>I', camg)) \
        + extra + chunk(b'STPS', deep) + chunk(b'BODY', body(idx, planes))
    return dict(iff=b'FORM' + struct.pack('>I', len(form)) + form, src=src, got=got, idx=idx, pal=pal, segw=segw,
                planes=planes, didx=didx, dpal=dpal, score=ps.score(src, got), mode=mode, method=method, k=k, slots=slots, variant=variant)


def preview(got, mode):
    """What the screen shows: pixels stretched to 640x512 so the shape matches the monitor."""
    h, w, _ = got.shape
    return Image.fromarray(got.astype(np.uint8)).resize((640, 512), Image.NEAREST) if (w, h) != (640, 512) else \
        Image.fromarray(got.astype(np.uint8))


def parse(data):
    """Chunk walker for the selftest: [(tag, offset, payload)], asserts FORM size and even chunk offsets."""
    assert data[:4] == b'FORM' and data[8:12] == b'ILBM'
    assert struct.unpack('>I', data[4:8])[0] == len(data) - 8 and len(data) % 2 == 0
    out, o = [], 12
    while o < len(data):
        assert o % 2 == 0
        n = struct.unpack('>I', data[o + 4:o + 8])[0]
        out.append((data[o:o + 4], o, data[o + 8:o + 8 + n]))
        o += 8 + n + (n & 1)
    assert o == len(data)
    return out


def decode(chunks, h, planes):
    """Palette (h,K,3) per line as the Amiga would show it, from CMAP + PCHG/STPC, and (w,h,idx) from BODY."""
    c = {t: p for t, _, p in chunks}
    w, hh = struct.unpack('>HH', c[b'BMHD'][:4])
    assert hh == h and c[b'BMHD'][8] == planes
    base = [tuple(c[b'CMAP'][3 * i:3 * i + 3]) for i in range(len(c[b'CMAP']) // 3)]
    assert len(base) == 1 << planes and all(v % 17 == 0 for t in base for v in t)
    pal = np.empty((h, 1 << planes, 3))
    pal[:] = base
    if b'PCHG' in c:
        d = c[b'PCHG']
        comp, flags, start, cnt, mn, mx, maxch, total = struct.unpack('>HHhHHHHI', d[:18])
        assert (comp, flags, start, cnt) == (0, 1, 0, h)
        nm = (cnt + 31) // 32
        mask = struct.unpack('>%dI' % nm, d[18:18 + 4 * nm])
        o, seen = 18 + 4 * nm, 0
        for y in range(h):
            if mask[y // 32] & (0x80000000 >> (y % 32)):
                if y:
                    pal[y] = pal[y - 1]
                small, big = d[o], d[o + 1]
                assert big == 0
                o += 2
                for _ in range(small):
                    wd = struct.unpack('>H', d[o:o + 2])[0]
                    o += 2
                    seen += 1
                    assert mn <= wd >> 12 <= mx
                    pal[y, wd >> 12] = [(wd >> s & 15) * 17 for s in (8, 4, 0)]
            elif y:
                pal[y] = pal[y - 1]
        assert o == len(d) and seen == total
        return w, pal[:, None]
    d = c[b'STPC']
    ver, fl, first, cnt, slots, segw, reg, rsv = struct.unpack('>HHHHHHHH', d[:STPC_HEAD])
    if ver == 2:   # method C: replay what the copper does along each line
        run, cc = reg, rsv
        rp = [p for p in range(4) if run >> p & 1]
        cyc = [cc >> (4 + 4 * i) & 15 for i in range(cc & 15)]
        assert (fl, first, cnt, planes) == (1, 0, h, 2) and slots * segw == w and cyc and run < 16
        assert set(rp) | set(cyc) == {0, 1, 2, 3} and cyc[0] not in rp
        cw = len(rp) + slots
        assert len(d) == STPC_HEAD + 2 * h * cw
        wd = np.frombuffer(d[STPC_HEAD:], '>u2').reshape(h, cw).astype(int)
        assert wd.max() < 0x1000
        rgb = np.stack([(wd >> 8) & 15, (wd >> 4) & 15, wd & 15], 2) * 17.0
        out = np.empty((h, slots, 4, 3))
        for y in range(h):
            st = np.zeros((4, 3))
            for i, p in enumerate(rp):
                st[p] = rgb[y, i]
            for k in range(slots):
                st[cyc[k % len(cyc)]] = rgb[y, len(rp) + k]
                out[y, k] = st
        return w, out
    assert (ver, fl, first, cnt, reg, rsv) == (1, 1, 0, h, 1, 0) and slots * segw == w
    assert len(d) == STPC_HEAD + 2 * h * slots
    wd = np.frombuffer(d[STPC_HEAD:], '>u2').reshape(h, slots).astype(int)
    assert wd.max() < 0x1000
    ink = np.stack([(wd >> 8) & 15, (wd >> 4) & 15, wd & 15], 2) * 17.0
    return w, np.stack([np.broadcast_to(np.asarray(base[0], float), ink.shape), ink], 2)


def unbody(data, w, h, planes):
    bpr = (w + 15) // 16 * 2
    assert len(data) == h * planes * bpr
    a = np.frombuffer(data, np.uint8).reshape(h, planes, bpr)
    idx = np.zeros((h, w), np.uint8)
    for p in range(planes):
        idx |= np.unpackbits(a[:, p], axis=1)[:, :w] << p
    return idx


def selftest():
    # synthetic: diagonal colour gradient plus a hard-edged box, any size (resized to the mode)
    yy, xx = np.mgrid[0:128, 0:160]
    img = np.stack([xx * 255 // 159, yy * 255 // 127, 255 - xx * 255 // 159], 2).astype(float)
    img[40:90, 50:110] = (240, 200, 20)
    for mode in ('lores', 'hires'):
        w, h = MODES[mode][:2]
        src = np.asarray(Image.fromarray(img.astype(np.uint8)).resize((w, h), Image.BICUBIC), float)
        for method in 'BCD':
            for dither in ('NONE', 'FS', 'BAYER2'):
                if mode == 'hires' and dither != 'FS':
                    continue  # hires FS covers the larger path; the cheap dithers are checked at lores
                r = convert(src, method, dither, mode)
                ch = parse(r['iff'])
                tags = [t for t, _, _ in ch]
                if method == 'C' and dither != 'FS':
                    continue  # C is FS only in use; one dither proves the chunk
                assert tags == [b'BMHD', b'CMAP', b'CAMG', b'PCHG' if method == 'B' else b'STPC', b'STPS',
                                b'BODY'], tags
                sd = dict((t, p) for t, _, p in ch)[b'STPS']
                ver, pl8, ncol, z = struct.unpack('>HHHH', sd[:8])
                at = 8 + ncol * 3 + (ncol * 3 & 1)
                assert (ver, pl8, z) == (1, 8, 0) and 1 <= ncol <= 256 and len(sd) == at + h * 8 * ((w + 15) // 16 * 2)
                assert sd[8:8 + ncol * 3] == r['dpal'] and (unbody(sd[at:], w, h, 8) == r['didx']).all(), 'STPS round trip'
                dview = np.frombuffer(r['dpal'], np.uint8).reshape(-1, 3)[r['didx']].astype(float)
                assert np.abs(dview - src).mean() < 12, 'STPS palette far from the source'
                w2, pal = decode(ch, h, r['planes'])
                assert w2 == w
                bodyd = dict((t, p) for t, _, p in ch)[b'BODY']
                idx = unbody(bodyd, w, h, r['planes'])
                assert (idx == r['idx']).all(), 'BODY round trip'
                again = ps.render(idx, pal, r['segw'])
                assert np.abs(again - r['got']).max() == 0, 'chunk palette does not reproduce the preview'
                assert r['pal'].max() <= 255 and (r['pal'] % 17 == 0)[:, :, 1:].all()
                if method == 'C':
                    assert (r['pal'] % 17 == 0).all() and r['variant'] in C_VARIANTS
                print('ok %-5s %s %-6s raw %.2f view %.2f  %d bytes %s' % (mode, method, dither, *r['score'], len(r['iff']),
                                                                    r['variant'] or ''))
    # W228: a flat colour between 12-bit steps must come out as that colour on average (median line: the dither's
    # first lines carry a start-up error; with all pens rounded to one colour every line is 4 off)
    flat = np.broadcast_to(np.array([190.0, 170.0, 140.0]), (256, 640, 3)).copy()
    r = convert(flat, 'C', 'FS', 'hires')
    assert np.median(np.abs(r['got'].mean(1) - flat.mean(1)).max(1)) < 1, 'flat colour drifts: pens do not bracket it'
    print('selftest ok')


def main(argv):
    import argparse
    if argv == ['--selftest']:
        return selftest()
    a = argparse.ArgumentParser()
    a.add_argument('input')
    a.add_argument('--out', required=True)
    a.add_argument('--preview')
    a.add_argument('--method', choices='BCD', default='C')
    a.add_argument('--dither', choices=('NONE', 'FS', 'BAYER2'), default='FS')
    a.add_argument('--mode', choices=sorted(MODES), default='hires')
    a.add_argument('--pens', choices=sorted(ps.STOCK), default='ks2')
    a.add_argument('--k', type=int, choices=(1, 2, 3), default=3, help='method B: free pens per line')
    a.add_argument('--slots', type=int, default=40, help='method D: strips per line')
    a.add_argument('--fit', choices=('contain', 'stretch'), default='contain')
    o = a.parse_args(argv)
    r = convert(o.input, o.method, o.dither, o.mode, o.pens, o.k, o.slots, o.fit)
    open(o.out, 'wb').write(r['iff'])
    if o.preview:
        preview(r['got'], o.mode).save(o.preview)
    print('%s %s%s %s %s: %d bytes, raw %.2f view %.2f' % (o.out, o.method, r['variant'] or '', o.dither, o.mode,
                                                         len(r['iff']), *r['score']))


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
