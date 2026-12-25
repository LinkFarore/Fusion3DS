# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""finish.py <home|details> <work folder> <width> <out.jpg> [quality]: puts the strips of light <kind>-<pass>-<strip>.raw
together (the mean of the passes), then noise filter, tone curve, grain, JPEG in grey."""
import glob
import sys
import numpy as np
from PIL import Image

CURVE = {  # light after the film curve -> grey value of the picture
    'home': ([.44, .507, .532, .604, .681, .81, .90, .935], [.10, .24, .29, .42, .55, .75, .92, 1.0]),
    'details': ([.40, .487, .586, .735, .831, .889, .96], [.04, .17, .34, .57, .77, .91, 1.0]),
}


def film(x):
    return np.clip(x * (1 + x / 4.84) / (1 + x), 0, 1) ** (1 / 2.2)


def box(a, r):
    """Mean over a square of 2r+1 pixels."""
    for ax in (0, 1):
        c = np.cumsum(np.pad(a, [(r + 1, r) if i == ax else (0, 0) for i in (0, 1)], mode='edge'), axis=ax, dtype=np.float64)
        n = a.shape[ax]
        a = ((np.take(c, range(2 * r + 1, 2 * r + 1 + n), axis=ax) - np.take(c, range(n), axis=ax)) / (2 * r + 1)).astype(np.float32)
    return a


def clean(A, B, radius=6, k=.9):
    """Non-local means over two passes of the same picture: their difference tells how noisy each place is, so patches count
    as equal as far as the noise allows. Keeps edges and smooths along them."""
    g = (A + B) / 2
    p = np.pad(g, 1, mode='reflect')      # single stray pixels first
    n = np.stack([p[1 + a:1 + a + g.shape[0], 1 + b:1 + b + g.shape[1]] for a in (-1, 0, 1) for b in (-1, 0, 1) if a or b])
    g = np.clip(g, n.min(0), n.max(0))
    v = box((A - B) ** 2 / 4, 3) + 1e-7
    print('noise before %.2f / 255' % (np.sqrt(np.median(v)) * 255))
    h, w = g.shape
    R = radius
    G, V = np.pad(g, R, mode='reflect'), np.pad(v, R, mode='reflect')
    num, den = np.zeros_like(g), np.zeros_like(g)
    for a in range(-R, R + 1):
        for b in range(-R, R + 1):
            if a * a + b * b > R * R + 1:
                continue
            q, u = G[R + a:R + a + h, R + b:R + b + w], V[R + a:R + a + h, R + b:R + b + w]
            d = ((g - q) ** 2 - (v + np.minimum(u, v))) / (k * k * (v + u))
            f = np.exp(-np.maximum(box(d, 1), 0))
            num += f * q
            den += f
    g = num / den
    for ax in (0, 1):                     # half a pixel of softness takes the last roughness off the bright rims
        g = .68 * g + .16 * (np.roll(g, 1, ax) + np.roll(g, -1, ax)) if ax else np.concatenate([g[:1], .68 * g[1:-1] + .16 * (g[:-2] + g[2:]), g[-1:]])
        if ax:
            g[:, 0], g[:, -1] = g[:, 1], g[:, -2]
    return g


def spline(x, xs, ys):
    """Monotone cubic through the points of a curve (Fritsch-Carlson)."""
    xs, ys = np.array(xs), np.array(ys)
    h, d = np.diff(xs), np.diff(ys) / np.diff(xs)
    m = np.concatenate([[d[0]], 2 / (1 / d[1:] + 1 / d[:-1]), [d[-1]]])
    i = np.clip(np.searchsorted(xs, x) - 1, 0, len(h) - 1)
    t = np.clip((x - xs[i]) / h[i], 0, 1)
    return (2 * t ** 3 - 3 * t ** 2 + 1) * ys[i] + (t ** 3 - 2 * t ** 2 + t) * h[i] * m[i] + (3 * t ** 2 - 2 * t ** 3) * ys[i + 1] + (t ** 3 - t ** 2) * h[i] * m[i + 1]


def picture(kind, work, w):
    passes = sorted({f.rsplit('-', 1)[0] for f in glob.glob(f'{work}/{kind}-*.raw')})
    light = [np.concatenate([np.fromfile(f, np.float32) for f in sorted(glob.glob(p + '-*.raw'))]).reshape(-1, w) for p in passes]
    light = [a for a in light if len(a) == w * 9 // 16]   # only whole passes
    print(kind, len(light), 'passes')
    g = spline(clean(film(light[0]), film(light[1])), *CURVE[kind])
    print(kind, 'grey at 0 1 10 50 90 99 100 %:', np.percentile(g, [0, 1, 10, 50, 90, 99, 100]).round(2))
    grain = np.random.default_rng(11).normal(0, 1, g.shape)
    return np.clip(g * 255 + grain * .85, 0, 255).round().astype(np.uint8)


if __name__ == '__main__':
    kind, work, w, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    Image.fromarray(picture(kind, work, w), 'L').save(out, quality=int(sys.argv[5]) if len(sys.argv) > 5 else 94, optimize=True)
