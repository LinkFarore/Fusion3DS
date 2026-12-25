# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""The tile of the theme "aero": a cushion of clear gel over a white body, lit by a bright sky. Called by make.py."""
import numpy as np
from PIL import Image

N, SS = 576, 4


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def box(x, y, half, r, p=2.3):
    """Distance to a square with soft (superelliptic) corners; negative inside."""
    qx, qy = np.abs(x) - half + r, np.abs(y) - half + r
    a, b = np.maximum(qx, 0), np.maximum(qy, 0)
    return (a ** p + b ** p) ** (1 / p) + np.minimum(np.maximum(qx, qy), 0) - r


def blur(a, s):
    r = int(3 * s + 1)
    k = np.exp(-.5 * (np.arange(-r, r + 1) / s) ** 2)
    k /= k.sum()
    for ax in (0, 1):
        a = np.apply_along_axis(lambda v: np.convolve(np.pad(v, r), k, 'valid'), ax, a)
    return a


def mix(a, b, t):
    return a + (b - a) * t[..., None]


def C(h):
    c = np.array([int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)])
    return np.where(c < .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def sky(rx, ry, rz):
    """What the glass mirrors: a bright bank of cloud above with a clear edge, blue between, water below."""
    up = ry
    c = np.zeros(rx.shape + (3,)) + C('#5cc4ee')
    c = mix(c, C('#1c86c8'), smooth(.02, -.35, up))
    c = mix(c, C('#8fe9ef') * 1.1, smooth(-.45, -.95, up))
    c = mix(c, np.array([1.5, 1.6, 1.65]), smooth(.16, .24, up + .06 * rx))
    return c


def render():
    n = N * SS
    g = (np.arange(n) + .5) / SS - N / 2
    x, y = np.meshgrid(g, -g)  # y up
    d = box(x, y, 264, 92)
    s = -d  # depth into the tile
    w = box(x, y, 194, 32)  # the well of the icon, 8 px wider than the icon

    # relief: a round edge, a slightly domed face, a soft lip into the well
    B = 34.
    e = np.clip(s / B, 0, 1)
    h = 27 * np.sqrt(np.maximum(0, 1 - (1 - e) ** 2.2)) + 5 * smooth(0, 100, s)
    h -= 9 * smooth(9, -5, w)
    gy, gx = np.gradient(h, 1 / SS)
    gy = -gy
    lim = np.maximum(1, np.hypot(gx, gy) / 3.2)
    gx, gy = gx / lim, gy / lim
    q = 1 / np.sqrt(gx * gx + gy * gy + 1)
    nx, ny, nz = -gx * q, -gy * q, q
    rx, ry, rz = 2 * nz * nx, 2 * nz * ny, 2 * nz * nz - 1
    v = (y + 264) / 528  # 0 bottom, 1 top

    # body: white gel, colder below; light that came in from above collects at the bottom
    c = mix(mix(np.zeros(x.shape + (3,)) + C('#a9def5'), C('#d9f1fb'), smooth(.0, .5, v)), C('#f6fcff'), smooth(.42, 1., v)) * .97
    pool = np.exp(-((x / 215) ** 2 + ((y + 262) / 74) ** 2))
    c = c + pool[..., None] * np.array([.22, .30, .26])
    # the edge is thick glass: it takes the colour of water, deeper at the outside and below
    deep = np.exp(-np.maximum(s, 0) / 9.5)
    c = mix(c, C('#17a4dd'), np.clip(deep * (.98 - .25 * v), 0, 1))
    c = mix(c, C('#0a6fae'), np.clip(np.exp(-np.maximum(s, 0) / 3.4) * (.85 - .35 * v), 0, 1))
    # a bright line where the edge turns into the face (light led along inside the glass)
    ring = np.exp(-((s - 19) / 6.5) ** 2)
    c = c + ring[..., None] * np.array([.34, .42, .44]) * (.55 + .75 * smooth(.45, 0, v) + .3 * smooth(.7, 1, v))[..., None]

    # mirror
    F = .045 + .95 * (1 - np.clip(nz, 0, 1)) ** 3.2
    F = np.clip(F, 0, .62)
    c = mix(c, sky(rx, ry, rz), F)
    hl = np.maximum(0, nx * -.22 + ny * .80 + nz * .558)
    c = c + (1.3 * hl ** 90 + .35 * hl ** 14 * smooth(.3, .9, v))[..., None]

    # seen from the side the edge is thicker still: a clear outline on every ground
    out = np.exp(-(np.maximum(s, 0) / 5.2) ** 2)
    c = mix(c, mix(np.zeros(c.shape) + C('#0b6fb0'), C('#2ba6e0'), smooth(.1, 1., v)), .88 * out)

    # the upper reflection: covers the top to a curved edge just above the middle
    ed = -6 + 30 * (x / 264) ** 2
    m = smooth(8, 14, s) * smooth(-1.6, 1.6, y - ed) * smooth(-1, 5, w)
    c = mix(c, np.array([.93, .985, 1.0]), m * (.38 + .42 * smooth(0, 1, (y - ed) / 250)))
    below = smooth(-1, 5, w) * smooth(1.6, -1.6, y - ed) * smooth(9, 17, s) * np.exp(-np.maximum(ed - y, 0) / 95)
    c = mix(c, C('#8fd3f1'), .42 * below)

    # the well: shadow under its upper lip, light on the lower one
    lip = np.exp(-(w / 5.) ** 2)
    c = mix(c, C('#0c86c6'), np.clip(lip * (.42 + .40 * smooth(-.7, .8, y / 194)), 0, 1))
    lo = np.exp(-((w - 6.5) / 4.) ** 2) * smooth(.2, -.9, y / 194)
    c = c + (lo * .5)[..., None]
    c = mix(c, C('#1487c8'), .84 * smooth(0, -6, w))

    a = np.clip(.5 - d * SS, 0, 1)
    c = np.clip(c, 0, 1)
    ds = lambda z: z.reshape((N, SS, N, SS) + z.shape[2:]).mean((1, 3))
    A = ds(a)
    P = ds(c * a[..., None]) / np.maximum(A, 1e-6)[..., None]
    P = np.where(P < .0031308, P * 12.92, 1.055 * np.maximum(P, 1e-9) ** (1 / 2.4) - .055)
    # shadow: blue, soft, inside of the margin
    g = np.arange(N) + .5 - N / 2
    X, Y = np.meshgrid(g, g)
    sh = blur(np.clip(.5 - box(X, Y - 7, 257, 92), 0, 1), 6.5)
    edge = np.minimum.reduce([X + N / 2, N / 2 - X, Y + N / 2, N / 2 - Y])
    sh = sh * .52 * smooth(0, 9, edge)
    al = A + sh * (1 - A)
    col = (P * A[..., None] + np.array([.02, .20, .38]) * (sh * (1 - A))[..., None]) / np.maximum(al, 1e-6)[..., None]
    rng = np.random.default_rng(4)
    col = col * 255 + (rng.random(col.shape) - rng.random(col.shape)) * .5 + .5
    al = al * 255 + (rng.random(al.shape) - .5) * (al > .004) * (al < .996) + .5
    out = np.dstack([col, al]).clip(0, 255).astype('u1')
    out[out[..., 3] == 0] = 0
    return Image.fromarray(out, 'RGBA')


if __name__ == '__main__':
    import sys
    render().save(sys.argv[1], optimize=True)
