# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Flat pictures: eyes, brows, mouths, mustaches, glasses, moles, face lines. Coordinates run 0..100, x to the right, y down."""

import numpy as np, math
from PIL import Image, ImageDraw, ImageChops

K = 8
BLACK = (0, 0, 0, 255)
CLEAR = (0, 0, 0, 0)
WHITE = (0, 255, 0, 255)
IRIS = (0, 0, 255, 255)
SHADOW = (255, 0, 0, 255)  # in an eye: white, eye colour, light blue make-up on the lid
LIP = (255, 0, 0, 255)
DARKLIP = (0, 255, 0, 255)
TOOTH = (0, 0, 255, 255)  # in a mouth: lip colour, darker lip colour, white
SOLID = (255, 255, 255, 255)  # brows, mustaches, glasses frames, moles: the game brings the colour


def smooth(p, closed=False, n=10):
    """a soft curve through all points"""
    p = [np.array(a, float) for a in p]
    N = len(p)
    out = []
    if N < 3:
        return [tuple(a) for a in p]
    for i in range(N if closed else N - 1):
        a, b, c, d = (
            (p[(i - 1) % N], p[i], p[(i + 1) % N], p[(i + 2) % N])
            if closed
            else (p[max(i - 1, 0)], p[i], p[i + 1], p[min(i + 2, N - 1)])
        )
        for k in range(n):
            t = k / n
            out.append(
                tuple(
                    0.5
                    * (
                        (2 * b)
                        + (c - a) * t
                        + (2 * a - 5 * b + 4 * c - d) * t * t
                        + (3 * b - a - 3 * c + d) * t**3
                    )
                )
            )
    if not closed:
        out.append(tuple(p[-1]))
    return out


class Pen:
    def __init__(s, w=64, h=None):
        s.w, s.h = w, h or w
        s.im = Image.new("RGBA", (s.w * K, s.h * K), CLEAR)
        s.fx, s.fy = s.w * K / 100, s.h * K / 100
        s.mask = None

    def _put(s, draw, c):
        m = Image.new("L", s.im.size, 0)
        draw(ImageDraw.Draw(m))
        if s.mask:
            m = ImageChops.multiply(m, s.mask)
        if c[3] not in (0, 255):
            m = m.point(lambda v: v * c[3] // 255)
            under = s.im
            top = Image.new("RGBA", s.im.size, c[:3] + (255,))
            top.putalpha(m)
            s.im = Image.alpha_composite(under, top)
        else:
            s.im.paste(Image.new("RGBA", s.im.size, c), (0, 0), m)

    def _q(s, p):
        return [(x * s.fx, y * s.fy) for x, y in p]

    def oval(s, x, y, rx, ry, c, turn=0):
        p = [
            (
                x + rx * math.cos(a) * math.cos(turn) - ry * math.sin(a) * math.sin(turn),
                y + rx * math.cos(a) * math.sin(turn) + ry * math.sin(a) * math.cos(turn),
            )
            for a in np.linspace(0, 2 * math.pi, 72, endpoint=False)
        ]
        s._put(lambda d: d.polygon(s._q(p), fill=255), c)

    def shape(s, p, c, soft=True):
        """filled area through the points; soft=False gives straight edges and sharp corners"""
        q = smooth(p, True) if soft else p
        s._put(lambda d: d.polygon(s._q(q), fill=255), c)

    def stroke(s, p, w, c, soft=True):
        """a line through the points. w: one thickness, or a list of thicknesses spread along the line"""
        q = np.array(smooth(p, False, 16) if soft else p, float)
        d = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]
        L = d[-1] or 1
        n = max(int(L * 2.5), 8)
        t = np.linspace(0, L, n)
        x = np.interp(t, d, q[:, 0])
        y = np.interp(t, d, q[:, 1])
        W = (
            np.interp(t / L, np.linspace(0, 1, len(w)), w)
            if isinstance(w, (list, tuple))
            else np.full(n, w)
        )

        def draw(D):
            for a, b, r in zip(x, y, W / 2):
                D.ellipse(
                    [(a - r) * s.fx, (b - r) * s.fy, (a + r) * s.fx, (b + r) * s.fy], fill=255
                )

        s._put(draw, c)

    def inside(s, p, soft=True):
        """everything drawn from now on stays inside this area; inside(None) ends it"""
        if p is None:
            s.mask = None
            return
        m = Image.new("L", s.im.size, 0)
        ImageDraw.Draw(m).polygon(s._q(smooth(p, True) if soft else p), fill=255)
        s.mask = m

    def rub(s, p, soft=True):
        s.shape(p, CLEAR, soft)

    def fade(s, x, y, rx, ry, c, strength=1.0):
        """a soft spot without a hard edge (cheeks, shadows)"""
        Y, X = np.mgrid[0 : s.h * K, 0 : s.w * K]
        r = np.hypot((X / s.fx - x) / rx, (Y / s.fy - y) / ry)
        a = np.clip(1 - r, 0, 1)
        a = (a * a * (3 - 2 * a) * 255 * strength * c[3] / 255).astype("uint8")
        m = Image.fromarray(a)
        if s.mask:
            m = ImageChops.multiply(m, s.mask)
        top = Image.new("RGBA", s.im.size, c[:3] + (255,))
        top.putalpha(m)
        s.im = Image.alpha_composite(s.im, top)

    def get(s):
        a = np.asarray(s.im).astype(float).reshape(s.h, K, s.w, K, 4)
        al = a[..., 3:] / 255
        c = (a[..., :3] * al).sum((1, 3))
        w = al.sum((1, 3))
        c = np.where(w > 0, c / np.maximum(w, 1e-6), 0)
        return Image.fromarray(
            np.concatenate([c, w / (K * K) * 255], -1).round().astype("uint8"), "RGBA"
        )
