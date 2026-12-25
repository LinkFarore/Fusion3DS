# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""tile.png: the traced plate, cut out smoothly, with a soft shadow and a little light around it."""
import numpy as np
from PIL import Image

S = 576


def rounded(half, r, dx=0, dy=0, n=S):
    y, x = (np.mgrid[0:n, 0:n].astype(np.float32) + .5) * S / n - S / 2
    x, y = np.abs(x - dx) - (half - r), np.abs(y - dy) - (half - r)
    return np.hypot(np.maximum(x, 0), np.maximum(y, 0)) + np.minimum(np.maximum(x, y), 0) - r


def make(exe, work, trace, passes):
    from make import film, blur
    raw = trace(exe, work, 'tile', S, S, passes, 4)
    c = raw[..., :3]
    c = c + blur(np.minimum(c, 5), [(.05, 2.5, 2.5), (.05, 9, 9), (.03, 24, 24)])
    c = film(c * 1.0) ** (1 / 2.2)
    rng = np.random.default_rng(3)
    c = c + rng.normal(0, .0045, (S, S, 1)) + (rng.random((S, S, 3)) - .5) / 255
    d = rounded(264, 90)
    cover = np.clip(.5 - d, 0, 1)
    # shadow, a bit lower than the plate; it is gone before the border of the picture
    e = np.maximum(rounded(258, 90, 0, 6), 0)
    shade = np.exp(-(e / 9.5) ** 2) * .74
    halo = np.exp(-np.maximum(d, 0) / 5.5) * .34
    edge = np.clip((S / 2 - np.maximum(*np.abs(np.mgrid[0:S, 0:S] + .5 - S / 2))) / 10, 0, 1)
    out_a = 1 - (1 - shade) * (1 - halo)
    glow = np.array([.05, .42, .95]) * (halo / np.maximum(out_a, 1e-4))[..., None]
    out_a = out_a * edge
    a = cover + (1 - cover) * out_a
    rgb = (np.clip(c, 0, 1) * cover[..., None] + glow * ((1 - cover) * out_a)[..., None]) / np.maximum(a, 1e-4)[..., None]
    a = np.where(a < 1.5 / 255, 0, a)
    rgb[a == 0] = 0
    return Image.fromarray((np.dstack([np.clip(rgb, 0, 1), a]) * 255 + .5).astype(np.uint8), 'RGBA')
