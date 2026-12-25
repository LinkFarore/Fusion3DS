# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Tone and shadow of the tile."""
import numpy as np
from grade import blur, srgb, curve
def finish(a):
    n = a.shape[0]; u = n / 576
    al = a[..., 3:4]; c = srgb(curve(a[..., :3] / np.maximum(al, 1e-4)))
    lift = np.array([.05, .03, .09]); c = lift + c * (1 - lift)
    m = al.astype('f4')
    def sh(dy, s, k):
        q = np.roll(m, int(round(dy * u)), 0); return blur(q, s * u) * k
    y, x = np.mgrid[0:n, 0:n]; e = np.minimum(np.minimum(x, n - 1 - x), np.minimum(y, n - 1 - y)) / u
    s = np.clip(np.maximum(sh(5, 6.5, .50), sh(2, 2.5, .42)), 0, 1) * np.clip(e / 9, 0, 1)[..., None]
    sc = np.array([.17, .07, .33])
    A = al + s * (1 - al); rgb = (c * al + sc * s * (1 - al)) / np.maximum(A, 1e-4)
    rng = np.random.default_rng(1); rgb = rgb + rng.normal(0, .004, (n, n, 1))
    out = np.concatenate([rgb, A], 2) * 255 + rng.random((n, n, 1)) * np.array([1, 1, 1, 0]) + np.array([0, 0, 0, .5])
    out = np.clip(np.floor(out), 0, 255).astype(np.uint8); out[out[..., 3] < 2] = 0
    return out
