# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""The frame of a tile: a glossy plate with a well for the icon, lit from the upper left like the two pictures.
tile.py <out.png>. 576x576, grey + alpha; drawn at three times the size."""
import sys
import numpy as np
from PIL import Image

N, SS = 576, 3


def blur(a, s):
    """Gaussian blur along both axes (edges repeated)."""
    r = int(s * 3.2) + 1
    k = np.exp(-.5 * (np.arange(-r, r + 1) / s) ** 2)
    k /= k.sum()
    for ax in (0, 1):
        n = a.shape[ax]
        L = n + 2 * r
        p = np.pad(a, [(r, r) if i == ax else (0, 0) for i in (0, 1)], mode='edge')
        f = np.fft.irfft(np.fft.rfft(p, 2 * L, axis=ax) * np.fft.rfft(k, 2 * L).reshape([-1 if i == ax else 1 for i in (0, 1)]), axis=ax)
        a = np.take(f, np.arange(2 * r, 2 * r + n), axis=ax)
    return a


def sm(a, b, x):
    x = np.clip((x - a) / (b - a), 0, 1)
    return x * x * (3 - 2 * x)


def rsq(x, y, half, r, p=2.35):
    """Distance to a rounded square; the corner is a little fuller than a circle, so the outline has no kink."""
    qx, qy = np.abs(x) - (half - r), np.abs(y) - (half - r)
    mx, my = np.maximum(qx, 0), np.maximum(qy, 0)
    return (mx ** p + my ** p) ** (1 / p) + np.minimum(np.maximum(qx, qy), 0) - r


def build():
    n = N * SS
    c = (np.arange(n) + .5) / SS - N / 2
    x, y = np.meshgrid(c, c)
    out = rsq(x, y, 264, 92)          # the plate
    well = rsq(x, y, 197, 40)         # the well for the icon (the icon itself reaches to 186)
    # Height in pixels: a round shoulder, a face that rises a little towards the well, a soft lip, the floor.
    h = 19 * np.sqrt(np.maximum(1 - (1 - np.clip(-out / 24, 0, 1)) ** 2, 0)) + 4 * sm(-18, -72, out)
    h -= 9.5 * sm(8, -8, well)
    h = blur(h, 1.9 * SS)
    gy, gx = np.gradient(h, 1 / SS)
    nz = 1 / np.sqrt(1 + gx * gx + gy * gy)
    nx, ny = -gx * nz, -gy * nz
    # Diffuse light from the upper left, light of the room from above.
    l = np.array([-.42, -.62, .66])
    l /= np.linalg.norm(l)
    dif = np.maximum(nx * l[0] + ny * l[1] + nz * l[2], 0)
    room = .5 - .5 * ny
    g = .40 + .47 * dif + .12 * room
    # Gloss: what a mirror would show, a window at the upper left and a weak long one at the lower right.
    rx, ry, rz = 2 * nz * nx, 2 * nz * ny, 2 * nz * nz - 1
    ang = np.arctan2(np.hypot(rx, ry), rz)
    a = np.arctan2(ry, rx)
    win = sm(.55, .85, ang) * sm(1.75, 1.35, ang) * sm(1.25, .75, np.abs(np.angle(np.exp(1j * (a + 2.15)))))
    rim = sm(.8, 1.15, ang) * sm(1.9, 1.5, ang) * sm(1.0, .3, np.abs(np.angle(np.exp(1j * (a - .85)))))
    g += .34 * blur(win, 1.2 * SS) + .13 * blur(rim, 1.2 * SS)
    # A slow sheen over the face, and the shade the lip throws into the well.
    s = (x * .42 + y * .91) / 264
    g += .050 * sm(.35, -.95, s) - .045 * sm(-.1, 1.0, s)
    m = blur((well < 0).astype(float), 9 * SS)
    lip = np.roll(m, (int(7 * SS), int(5 * SS)), (0, 1))
    inside = sm(2, -5, well)
    g -= inside * .34 * np.clip(1.0 - lip, 0, 1) ** .9
    g -= .05 * inside
    # Contact shade all round the outer edge, so that the tile keeps its outline on a pale ground.
    g -= .10 * sm(-7, 0, out)
    g = np.clip(g, 0, 1)
    # The shadow under the plate, inside the margin of 24 px.
    cover = np.clip(.5 - out * SS, 0, 1)
    sh = blur((rsq(x, y - 6, 259, 90) < 0).astype(float), 7.0 * SS)
    near = blur((rsq(x, y - 2, 263, 91) < 0).astype(float), 2.4 * SS)
    edge = sm(288, 280, np.maximum(np.abs(x), np.abs(y)))
    sa = np.clip(.40 * sh + .22 * near, 0, 1) * edge
    al = cover + (1 - cover) * sa
    col = np.where(al > 1e-6, g * cover / np.maximum(al, 1e-6), 0)
    pre = lambda v: v.reshape(N, SS, N, SS).mean((1, 3))
    A, P = pre(al), pre(col * al)
    G = np.where(A > 1e-5, P / np.maximum(A, 1e-5), 0)
    rng = np.random.default_rng(3)
    G = G * 255 + rng.normal(0, .55, G.shape)
    A8 = np.clip(A * 255 + rng.uniform(-.5, .5, A.shape) * (A > .004) * (A < .996), 0, 255).round().astype(np.uint8)
    return np.dstack([np.clip(G, 0, 255).round().astype(np.uint8), A8])


if __name__ == '__main__':
    Image.fromarray(build(), 'LA').save(sys.argv[1], optimize=True)
