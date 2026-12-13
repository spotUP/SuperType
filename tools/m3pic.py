"""shared bits of the M3 rig checks: the test ILBM and the finder that reads the picture back from an RGB image"""
import struct

W, H = 199, 40


def bit(x, y):
    if x in (0, W - 1) or y in (0, H - 1):
        return 1   # full frame: the finder locates the picture by its longest runs
    return 1 if ((x // 3 + y // 2) % 3 == 0) or ((x * 7 + y * 5) % 13 < 3) or (60 < x < 90 and 10 < y < 30) else 0


def mask():
    return [[bit(x, y) for x in range(W)] for y in range(H)]


def ilbm(path):
    bpr = (W + 15) // 16 * 2
    body = bytearray()
    for y in range(H):
        for p in range(2):   # plane 0 = the mask, plane 1 = half of it: the OR is the mask
            row = bytearray(bpr)
            for x in range(W):
                if bit(x, y) and (p == 0 or x & 1):
                    row[x >> 3] |= 0x80 >> (x & 7)
            i = 0
            while i < bpr:   # ByteRun1
                k = 1
                while i + k < bpr and row[i + k] == row[i] and k < 128:
                    k += 1
                if k >= 3:
                    body += bytes([(257 - k) & 255, row[i]]); i += k; continue
                j = i
                while j < bpr and j - i < 128 and not (j + 2 < bpr and row[j] == row[j + 1] == row[j + 2]):
                    j += 1
                j = max(j, i + 1)
                body += bytes([j - i - 1]) + row[i:j]; i = j
    def ch(t, d):
        return t + struct.pack('>I', len(d)) + d + (b'\0' if len(d) & 1 else b'')
    bmhd = struct.pack('>HHhhBBBBHBBhh', W, H, 0, 0, 2, 0, 1, 0, 0, 10, 11, 640, 256)
    cmap = bytes([0xaa, 0xaa, 0xaa, 0, 0, 0, 0xff, 0xff, 0xff, 0x66, 0x88, 0xbb])
    form = b'ILBM' + ch(b'BMHD', bmhd) + ch(b'CMAP', cmap) + ch(b'BODY', bytes(body))
    open(path, 'wb').write(b'FORM' + struct.pack('>I', len(form)) + form)


def find(img):
    """img: PIL RGB image. Returns (ok, detail): the picture read back by its frame, scale from the frame runs,
    each picture pixel sampled at its centre and compared with the mask."""
    from collections import Counter
    w, h = img.size
    px = img.load()
    cnt = Counter(px[x, y] for y in range(0, h, 2) for x in range(0, w, 2))
    top = [c for c, _ in cnt.most_common(4)]
    # the two commonest colours of a KS 1.3 host shot are the screen and the host letterbox: try pen pairs
    res = (False, 'no picture frame found (%d x %d image)' % (w, h))
    for bg in top[:2]:
        # fg None: every colour but bg is on (a 2-plane picture blits in two pens, pixel value = pen; AGA rig 2026-12-05)
        for fg in top + [None]:
            if fg != bg:
                r = _find(img, px, w, h, bg, fg)
                if r[0]:
                    return r
                if 'no picture frame' not in r[1]:
                    res = r
    return res


def _find(img, px, w, h, bg, fg):
    def on(c):
        if fg is None:
            return c != bg
        return sum(abs(a - b) for a, b in zip(c, fg)) < sum(abs(a - b) for a, b in zip(c, bg))
    B = [[on(px[x, y]) for x in range(w)] for y in range(h)]
    def vrun(x, y):
        n = 0
        while y + n < h and B[y + n][x]:
            n += 1
        return n
    # the frame: a horizontal run with on-columns of the same length at both ends and an on bottom row, its
    # sizes whole multiples of W and H. The longest run alone also takes a window border line (the A500 3.1
    # grab had the title bar's bottom line at row 2: scale 3.106x0.025)
    found = None
    for y in range(h):
        x = 0
        while x < w and not found:
            if not B[y][x]:
                x += 1
                continue
            x0 = x
            while x < w and B[y][x]:
                x += 1
            hl = x - x0
            vl = min(vrun(x0, y), vrun(x - 1, y))
            kx, ky = round(hl / W), round(vl / H)
            if kx and ky and abs(hl - kx * W) <= 1 and abs(vl - ky * H) <= 1 \
                    and all(B[y + vl - 1][i] for i in range(x0, x0 + hl)):
                found = (hl, vl, x0, y)
        if found:
            break
    if not found:
        return False, 'no picture frame found (%d x %d image)' % (w, h)
    hl, vl, x0, y0 = found
    sx, sy = hl / W, vl / H
    M = mask()
    bad = sum(1 for y in range(H) for x in range(W)
              if B[int(y0 + (y + 0.5) * sy)][int(x0 + (x + 0.5) * sx)] != bool(M[y][x]))
    return bad == 0 and sx > 0.5, 'origin %d,%d scale %.3fx%.3f, %d of %d pixels differ' % (x0, y0, sx, sy, bad, W * H)
