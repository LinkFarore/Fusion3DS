# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Grade of the Vaporwave pictures: glow, colour offset, tone curve, grain. Linear float in, 8 bit sRGB out."""
import numpy as np

def srgb(x):
    x = np.clip(x, 0, 1)
    return np.where(x <= .0031308, x * 12.92, 1.055 * np.power(np.maximum(x, 1e-9), 1 / 2.4) - .055)

def box(a, r, axis):
    n = a.shape[axis]
    p = np.concatenate([np.repeat(np.take(a, [0], axis), r + 1, axis), a, np.repeat(np.take(a, [n - 1], axis), r, axis)], axis)
    c = np.cumsum(p, axis, dtype=np.float64)
    return ((np.take(c, range(2 * r + 1, n + 2 * r + 1), axis) - np.take(c, range(0, n), axis)) / (2 * r + 1)).astype(np.float32)

def blur(a, s):
    """gaussian blur by three box blurs, sigma s in pixels"""
    r = max(1, int(round(s * .98)))
    for _ in range(3):
        a = box(box(a, r, 0), r, 1)
    return a

def shift(a, scale, dx):
    """one channel, scaled around the centre and moved dx pixels, bilinear"""
    h, w = a.shape
    X = np.clip((np.arange(w) - w / 2 + .5) / scale + w / 2 - .5 - dx, 0, w - 1.001)
    Y = np.clip((np.arange(h) - h / 2 + .5) / scale + h / 2 - .5, 0, h - 1.001)
    xi, yi = X.astype(int), Y.astype(int)
    fx, fy = (X - xi)[None, :], (Y - yi)[:, None]
    t = a[yi][:, xi] * (1 - fx) + a[yi][:, xi + 1] * fx
    b = a[yi + 1][:, xi] * (1 - fx) + a[yi + 1][:, xi + 1] * fx
    return (t * (1 - fy) + b * fy).astype(np.float32)

def curve(x):
    """straight up to .62, then a long soft shoulder that ends at 1"""
    k = .62
    return np.where(x < k, x, k + (1 - k) * (1 - np.exp(-(np.maximum(x, k) - k) / (1 - k))))

def grade(a, scene, grain=True):
    h, w = a.shape[:2]
    u = w / 2560
    a = np.maximum(a, 0)
    soft = np.minimum(a, 2.5)
    g = .50 * blur(soft, 7 * u) + .30 * blur(soft, 30 * u) + .20 * blur(soft, 110 * u)
    k = .17 if scene == 'details' else .20
    halo = blur(np.maximum(soft - .85, 0), 20 * u) * np.array([1.0, .45, .62], 'f4')
    a = a * (1 - k) + g * k + halo * .30
    # colours part a little toward the edges, like an old tube
    a = np.dstack([shift(a[..., 0], 1 + .0007, 1.0 * u), a[..., 1], shift(a[..., 2], 1 - .0007, -1.0 * u)])
    y, x = np.mgrid[0:h, 0:w].astype('f4')
    r2 = ((x / w - .5) / .5) ** 2 * .62 + ((y / h - .5) / .5) ** 2 * .38
    a *= (1 - (.16 if scene == 'details' else .07) * r2 ** 1.4)[..., None]
    c = srgb(curve(a))
    s = .30 if scene == 'details' else .12
    c = c * (1 - s) + (c * c * (3 - 2 * c)) * s
    # faded print: shadows rise into violet, highlights lean to cream
    lift = np.array([.060, .030, .125], 'f4') if scene == 'details' else np.array([.12, .09, .17], 'f4')
    c = lift + c * (np.array([1.0, .985, .985], 'f4') - lift)
    l = c @ np.array([.3, .59, .11], 'f4')
    if grain:
        rng = np.random.default_rng(7)
        n = rng.normal(0, 1, (h, w)).astype('f4')
        n = n * .62 + blur(rng.normal(0, 1, (h, w)).astype('f4')[..., None], 1)[..., 0] * 1.6
        cn = rng.normal(0, 1, (h, w, 3)).astype('f4')
        amt = (.0085 + .008 * np.clip(1 - np.abs(l - .45) / .55, 0, 1))[..., None]
        c = c + amt * (n[..., None] * .8 + cn * .35)
    c = c * 255 + np.random.default_rng(3).random((h, w, 1)).astype('f4') - .0
    return np.clip(np.floor(c), 0, 255).astype(np.uint8)
