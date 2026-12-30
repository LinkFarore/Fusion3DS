# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Make-up, face lines, beards, shaved shadows, mustaches, glasses and the mole."""

from registry import *
import numpy as np
from PIL import Image, ImageDraw, ImageChops, ImageFilter
from flat import K, smooth


# ------------------------------------------------ helpers for painted layers
def area(p, *polys, soft=True, blur=0.0):
    """mask 0..1 of one or more filled outlines together"""
    m = Image.new("L", p.im.size, 0)
    d = ImageDraw.Draw(m)
    for q in polys:
        d.polygon(p._q(smooth(q, True) if soft else q), fill=255)
    if blur:
        m = m.filter(ImageFilter.GaussianBlur(blur * p.fx))
    return np.asarray(m).astype(float) / 255


def grid(p):
    Y, X = np.mgrid[0 : p.h * K, 0 : p.w * K]
    return X / p.fx, Y / p.fy


def lay(p, m, c):
    a = Image.fromarray(np.clip(m * c[3], 0, 255).round().astype("uint8"))
    t = Image.new("RGBA", p.im.size, c[:3] + (255,))
    t.putalpha(a)
    p.im = Image.alpha_composite(p.im, t)


def both(m):
    return np.maximum(m, m[:, ::-1])


def flip(pts):
    return [(100 - x, y) for x, y in pts]


def ramp(v, a, b):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def ring(x, y, rx, ry, turn=0, n=72, egg=0.0, full=1.0):
    """outline of an oval; egg > 0 makes the right end slimmer, full < 1 the whole oval plumper"""
    c, s = math.cos(turn), math.sin(turn)
    o = []
    for a in np.linspace(0, 2 * math.pi, n, endpoint=False):
        u = rx * math.copysign(abs(math.cos(a)) ** full, math.cos(a))
        v = ry * math.copysign(abs(math.sin(a)) ** full, math.sin(a)) * (1 - egg * math.cos(a))
        o.append((x + u * c - v * s, y + u * s + v * c))
    return o


def corners(q, r, n=8):
    """polygon with rounded corners; r: one radius or one per corner"""
    q = [np.array(a, float) for a in q]
    N = len(q)
    r = r if isinstance(r, (list, tuple)) else [r] * N
    o = []
    for i in range(N):
        a, b, c = q[i - 1], q[i], q[(i + 1) % N]
        u = (a - b) / np.linalg.norm(a - b)
        v = (c - b) / np.linalg.norm(c - b)
        s, e = b + u * r[i], b + v * r[i]
        k = 0.45
        s2, e2 = b + u * r[i] * k, b + v * r[i] * k
        for t in np.linspace(0, 1, n):
            o.append(
                tuple(
                    (1 - t) ** 3 * s
                    + 3 * (1 - t) ** 2 * t * s2
                    + 3 * (1 - t) * t * t * e2
                    + t**3 * e
                )
            )
    return o


def shrink(o, d):
    """the outline moved inwards by d (a number or a function of x,y)"""
    q = np.array(o, float)
    t = np.roll(q, -1, 0) - np.roll(q, 1, 0)
    t /= np.maximum(np.hypot(*t.T), 1e-6)[:, None]
    n = np.c_[-t[:, 1], t[:, 0]]
    c = q.mean(0)
    s = np.sign(((c - q) * n).sum())
    w = np.array([d(x, y) if callable(d) else d for x, y in q])
    return [tuple(a) for a in q + n * s * w[:, None]]


# ------------------------------------------------ make-up: even patches with a soft rim, one unit in height is 1.28 units in width
PINK = (238, 102, 119, 88)
ORANGE = (238, 153, 68, 105)
MINT = (136, 221, 204, 122)
PEACH = (255, 153, 102, 88)
PLUM = (
    119,
    85,
    85,
    105,
)  # soft and see-through; all are multiples of 17, the only steps that the small pictures of games have


def patch(p, c, x, y, rx, ry, turn=0.0, rim=0.76):
    """an oval on each cheek, evenly filled almost up to its rim"""
    X, Y = grid(p)
    u = X - x
    v = (Y - y) * 1.28
    a, b = math.cos(turn), math.sin(turn)
    lay(p, both(1 - ramp(np.hypot((u * a + v * b) / rx, (v * a - u * b) / ry), rim, 1.04)), c)


def rounds(p, c):
    patch(p, c, 27.6, 65, 10.8, 10.6)


def streak(p, c, x=24.4, y=62.6, rx=15, ry=7.6):
    patch(p, c, x, y, rx, ry, 0.42, 0.62)  # along the cheekbone, rising towards the ear


def lids(p, c, low=58.6):
    """fills the lid up to the brow and wraps around the outer corner of the eye, down to low"""
    X, _ = grid(p)
    m = area(
        p,
        [
            (45, 50),
            (42.6, 46.2),
            (36, 43.6),
            (28, 43),
            (20, 44.4),
            (14, 48),
            (11.6, min(52.6, low - 3.4)),
            (13, low - 2),
            (17, low),
            (21, low - 1.2),
            (24, min(54, low - 1.8)),
            (34, 52),
            (42, 52),
        ],
        blur=0.9,
    )
    lay(p, both(np.where(X < 49, m * (1 - 0.35 * ramp(X, 34, 45)), 0)), c)


@makeup(1, "Rosy glow")
def f(p):
    rounds(p, PINK)


@makeup(2, "Apricot glow")
def f(p):
    rounds(p, ORANGE)


@makeup(3, "Mint lids")
def f(p):
    lids(p, MINT)


@makeup(4, "Rosy cheekbones")
def f(p):
    streak(p, PINK)


@makeup(5, "Peachy cheekbones")
def f(p):
    streak(p, ORANGE)


@makeup(6, "Spring morning")
def f(p):
    lids(p, MINT)
    rounds(p, PINK)


@makeup(7, "Warm sunset")
def f(p):
    lids(p, PEACH)
    rounds(p, PINK)


@makeup(8, "Dinner date")
def f(p):
    lids(p, PLUM, 54.8)
    streak(p, PINK, 24.6, 66.4, 13, 6.4)


@makeup(9, "Sunny freckles")
def f(p):
    X, Y = grid(p)
    m = sum(
        1 - ramp(np.hypot(X - x * 1.5625, (Y - y * 1.5625) * 1.1) / r, 0.55, 1.1)
        for x, y, r in [
            (15, 38.5, 1.9),
            (19, 37.5, 2.1),
            (23.5, 39, 1.9),
            (17, 41.6, 2.1),
            (21, 41.8, 2.0),
            (25.4, 42.4, 1.7),
        ]
    )
    lay(
        p, both(m), (140, 74, 34, 205)
    )  # on the grid of the small picture, so that every dot stays a dot


UNDER = [(-3, 55), (-3, 99), (50, 99)]  # beyond the edge of the face


def whole(l):
    return l + flip(l)[::-1]


def lower(p, edge, blur):
    return area(
        p, whole(edge) + flip(UNDER) + UNDER[::-1], blur=blur
    )  # everything below an edge line (left half of it given)


def bare(p, y, rx, ry, blur):
    return 1 - area(
        p, ring(50, y, rx, ry, n=90, full=0.82), soft=False, blur=blur
    )  # the wide flat opening around the mouth


def back(p, x, k=0.4):
    X, Y = grid(p)
    return ramp(
        np.minimum(X, 100 - X) - np.interp(Y, [60, 76], [x, 2.6]), -k, k
    )  # ends in front of the ears, further back below them


GREY = (102, 136, 153, 105)
FULL = [(17.6, 57), (19.6, 60.8), (24.4, 64.4), (31, 66.6), (37, 67.1), (43.4, 66.4), (50, 66.1)]


@makeup(10, "Fresh shave")
def f(p):
    strap(p, GREY, 0.35)


@makeup(11, "Evening shadow")
def f(p):
    lay(
        p,
        lower(
            p,
            [(-3, 54.6), (6, 54.6), (12, 55), (15.4, 58.6), (19.4, 62.6), (25, 65)] + FULL[3:],
            0.45,
        )
        * bare(p, 74.2, 18.4, 4.9, 0.4)
        * back(p, 6.4, 0.8),
        GREY,
    )


# ------------------------------------------------ face lines: thin and only a little darker than the skin
INK = (0, 0, 0, 104)


def fine(p, *paths, w=1.8, c=INK, twice=True, ends=(0.5, 0.5)):
    """soft lines that run out at both ends"""
    q = Pen(p.w, p.h)
    for a in list(paths) + ([flip(a) for a in paths] if twice else []):
        q.stroke(a, [w * ends[0], w, w, w, w * ends[1]], SOLID)
    lay(p, np.asarray(q.im.filter(ImageFilter.GaussianBlur(0.1 * p.fx)))[..., 3] / 255, c)


@wrinkle(1, "Long day")
def f(p):
    fine(p, [(44, 52.6), (42.6, 56.4), (38.6, 60.2), (33, 63), (26.8, 64.8)])


@wrinkle(2, "Hollow cheeks")
def f(p):
    fine(p, [(10.4, 60.6), (16.2, 61), (21.6, 63), (25.4, 66.8), (27.4, 71.6), (28, 76.6)])


@wrinkle(3, "High cheekbones")
def f(p):
    fine(p, [(15, 57.2), (16.8, 61.2), (20.6, 64.2), (26.2, 65.4)])


@wrinkle(4, "First laugh lines")
def f(p):
    fine(p, [(44.6, 62.4), (41, 64.2), (37.4, 66.4), (34.4, 69.4)], ends=(1, 0.4))


@wrinkle(5, "Chubby cheeks")
def f(p):
    fine(p, [(14.6, 63.6), (19.6, 66.6), (25.4, 68.2), (31, 68.2), (36.4, 66.6), (41, 63.6)])


@wrinkle(6, "Soft double chin")
def f(p):
    fine(
        p,
        [(36, 82), (40.4, 83.9), (45, 84.9), (50, 85.2), (55, 84.9), (59.6, 83.9), (64, 82)],
        w=1.5,
        c=(0, 0, 0, 88),
        twice=False,
    )


@wrinkle(7, "Chin crease")
def f(p):
    fine(
        p,
        [(41.8, 82.7), (45.4, 83.5), (50, 83.6), (54.6, 83.5), (58.2, 82.7)],
        w=1.4,
        c=(0, 0, 0, 100),
        twice=False,
    )


@wrinkle(8, "Deep-set eyes")
def f(p):
    X, Y = grid(p)
    m = area(
        p,
        [
            (13, 49.4),
            (15.4, 45),
            (21, 42.4),
            (32, 41.8),
            (42, 43.2),
            (47, 46.6),
            (47.4, 55),
            (45.6, 60.4),
            (42.6, 59),
            (39.4, 55),
            (30, 54.6),
            (20, 54.6),
            (14.6, 53),
        ],
        blur=2.2,
    )
    m *= (1 - 0.5 * ramp(Y, 45, 56) * (1 - ramp(X, 37, 43))) * (0.66 + 0.34 * ramp(X, 16, 36))
    lay(p, both(np.where(X < 50, m, 0)), (0, 0, 0, 122))


@wrinkle(9, "Sunken cheeks")
def f(p):
    fine(p, [(25.6, 62.2), (22.8, 65), (21, 68.4), (20.2, 72.2)])


@wrinkle(10, "Laugh ticks")
def f(p):
    fine(
        p,
        [(16.6, 47.6), (12.6, 46.2)],
        [(16, 50.8), (12.2, 50.8)],
        [(16.6, 54), (12.6, 55.4)],
        w=1.4,
        ends=(1, 0.7),
    )


@wrinkle(11, "Wise old face")
def f(p):
    fine(p, [(16.6, 49.2), (12.6, 47.8)], [(16.6, 52.5), (12.6, 53.9)], w=1.4, ends=(1, 0.7))
    fine(
        p,
        [(20.6, 56.8), (24.8, 60.2), (31, 61.6), (37.2, 60.2), (41.2, 57.2)],
        [(33.8, 66.6), (30.4, 70), (28.4, 74), (27.8, 78.4)],
        [(26.8, 64.4), (23.8, 67.6), (22.2, 71.2), (21.8, 75.2)],
        w=1.7,
    )


# ------------------------------------------------ trimmed beards, painted on the skin
def strap(p, c, soft):
    """straight sideburns in front of the ears, a clear bend, then a narrow band along the jaw; the edges follow the pixels of the small picture"""
    X, Y = grid(p)
    e = [(-3, 54.69), (15.62, 54.69), (15.62, 65.4)] + smooth(
        [
            (15.62, 65.4),
            (17.2, 69.8),
            (20.8, 73.7),
            (26.6, 76.6),
            (33.4, 78),
            (41, 78.4),
            (50, 77.8),
        ]
    )
    k = np.minimum(X, 100 - X) - np.interp(Y, [60, 69], [7.81, 6.1])
    lay(
        p,
        area(p, e + flip(e)[::-1] + [(103, 99), (-3, 99)], soft=False, blur=soft)
        * ramp(k, -0.9, 0.9),
        c,
    )


def coat(p, edge, top=56.4, hole=1, rear=6.6, soft=0.18):
    """full hair colour with clear edges: a straight upper edge at the sideburns, then the line edge down to the middle; behind the ears it stops"""
    e = smooth(edge)
    lay(
        p,
        area(
            p,
            [(-3, top), (edge[0][0] - 0.6, top)]
            + e
            + flip(e)[::-1]
            + [(100.6 - edge[0][0], top), (103, top), (103, 99), (-3, 99)],
            soft=False,
            blur=soft,
        )
        * hole
        * back(p, rear),
        SOLID,
    )


@stubble(1, "Neat strap")
def f(p):
    strap(p, SOLID, 0.18)


@stubble(2, "Groomed full beard")
def f(p):
    coat(p, FULL, hole=bare(p, 74.2, 18.4, 4.9, 0.18))


# ------------------------------------------------ solid beards: they lie on every head, from the slimmest to the widest
class Body(Head):
    """a head by a table of (height, half width, front, back); it goes on below the chin, where a beard hangs"""

    def __init__(s, rows):
        super().__init__()
        s.t = np.array(rows, float).T

    def section(s, y):
        h = (y - 2) / 0.48
        return tuple(float(pchip(s.t[0], s.t[k], h)) for k in (1, 2, 3))


WIDE = [
    (4, 17.2, 19.2, 8),
    (8, 21.4, 21, 9),
    (13, 23.8, 22.3, 10),
    (20, 25.2, 22.9, 12),
    (28, 25.1, 22.9, 17),
    (37, 25.1, 22.8, 22),
    (46, 25, 22.7, 25),
    (60, 25, 22.6, 25.6),
]  # the skin of the wide heads
SLIM = Body(
    [
        (0, 4.6, 13, 4.8),
        (4, 7.6, 16.6, 4.8),
        (8, 9.8, 18.8, 4.8),
        (13, 12.2, 20.4, 5),
        (20, 15.4, 21.2, 6),
        (28, 18.6, 21.6, 9),
        (37, 21.2, 21.8, 13),
        (46, 23, 22, 18),
        (60, 24, 22, 24),
    ]
)


def hug(cols, low, rows=(0, 0.3, 0.68, 1), swell=(0.42, 1, 0.95, 0.5), wide=None):
    """cols, for the right half from the middle outwards: (direction, height) of the edge towards the face, (direction, height) of the outer edge, thickness; teeth included, the surface between the edges is calm.
    low: rows of the body below the chin. From both edges the beard goes in as far as the skin of the slimmest head
    """
    on = Body(low + (wide or WIDE))
    c = np.array(
        [(-a, t, -d, b, q) for a, t, d, b, q in cols[:0:-1]] + [tuple(q) for q in cols], float
    )
    C = len(c)
    R = len(rows)
    m = c.copy()
    m[1:-1] = (c[:-2] + 2 * c[1:-1] + c[2:]) / 4
    v = []
    i = []

    def inner(d, h):
        k = min(max((9 - h) / 6, 0), 1)
        return SLIM.point(rad(d), Y(max(h, 3)), -2.0) * [1 - 0.2 * k, 1, 1] - [
            0,
            0,
            k * (3 + 0.5 * max(3 - h, 0)),
        ]

    for r in range(-1, R + 1):
        for a, t, d, b, q in (
            c
            if r in (-1, R)
            else [c[k] * e + m[k] * (1 - e) for e in [abs(2 * rows[r] - 1) ** 2] for k in range(C)]
        ):
            if r < 0:
                p = inner(a, t - 1)
            elif r == R:
                p = inner(d, b + 2)
            else:
                g = rows[r]
                p = on.point(
                    rad(a + (d - a) * g), Y(t + (b - t) * g), q * (swell[r] if q > 0 else 1)
                )
            v.append(p)
    for r in range(R + 1):
        for k in range(C - 1):
            a = r * C + k
            b = a + C
            i += [(a, b, b + 1), (a, b + 1, a + 1)]
    for k, o in ((C - 1, 1), (0, -1)):
        i += [(k, k + r * C, k + (r + 1) * C)[::o] for r in range(1, R + 1)]  # closed at both ends
    M = Mesh(v, i)
    k = C * (R + 1)
    n = normals(np.array(v[:k]), [t for t in i if max(t) < k and min(t) >= C])[C:]
    M.n = np.vstack([n[:C], n, n[-C:]])
    return M  # light as if there were only the surface: no black tips


@beard_(1, "Chin button")
def f():
    return hug(
        [
            (0, 6.8, 0, 0.5, 0.65),
            (4, 7.7, 4.2, 0.7, 0.65),
            (7.4, 7.1, 7.8, 1.5, 0.5),
            (9.8, 5.2, 10, 3.1, 0.1),
        ],
        [(-3, 12, 15, 8), (0, 14.5, 17, 8)],
        wide=[(4, 17.2, 19.2, 8), (8, 21.4, 20.5, 9), (13, 23.8, 21.7, 10)],
    )


@beard_(2, "Scruffy chin fringe")
def f():
    return hug(
        [
            (0, 7.4, 0, -4.2, 1.6),
            (6.3, 9.6, 7.5, -2, 1.7),
            (12, 7.6, 15.5, -3.6, 1.6),
            (17.8, 9.8, 22.5, -0.8, 1.4),
            (23.4, 8.2, 29.5, -1.4, 1.2),
            (27.2, 9.8, 31.5, 1.8, 0.8),
            (29.4, 8.4, 32, 4.8, 0.3),
        ],
        [(-10, 8, 13, 8), (-5, 11, 15.6, 8), (-1, 14, 17.2, 8)],
    )


@beard_(3, "Captain of the sea")
def f():
    return hug(
        [
            (0, 8.2, 0, -6.2, 2.7),
            (8, 10.6, 6, -3.4, 2.8),
            (17, 8.4, 14, -6, 2.8),
            (26, 11, 24, -2.8, 2.7),
            (34, 10.4, 39, -1.9, 2.3),
            (43, 12.6, 54, 2, 1.7),
            (51, 16.6, 68, 7.4, 1.3),
            (58, 22.4, 78, 14.6, 1.1),
            (64, 29, 83.6, 22.6, 1.0),
            (69, 35.4, 86, 31, 0.75),
            (73, 41, 85.4, 38, 0.2),
            (77, 45, 82, 43, -1.2),
        ],
        [(-12, 9, 12.6, 8), (-6, 12.4, 16, 8), (-1, 15, 18, 8)],
    )


# ------------------------------------------------ mustaches: drawn on a true square 0..100 (middle 50, nose ends at 36, mouth at 54), the left half is kept
def hair_lip(p, o):
    p.shape([(min(2 * x, 100.5) if x < 50 else 101, y) for x, y in o], SOLID, False)


def ribbon(path, ws, cap=1.0):
    """outline of a band along a path; ws: widths spread along it; cap 1 = round ends, 0 = blunt"""
    q = np.array(smooth(path, False, 14), float)
    d = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]
    w = np.interp(d / d[-1], np.linspace(0, 1, len(ws)), ws) / 2
    t = np.gradient(q, axis=0)
    t /= np.hypot(*t.T)[:, None]
    n = np.c_[-t[:, 1], t[:, 0]]
    a = [tuple(x) for x in q + n * w[:, None]]
    b = [tuple(x) for x in q - n * w[:, None]]

    def end(c, t, n, r):
        return [
            tuple(c + n * r * math.cos(k) + t * r * math.sin(k) * cap)
            for k in np.linspace(0, math.pi, 10)[1:-1]
        ]

    return a + end(q[-1], t[-1], n[-1], w[-1]) + b[::-1] + end(q[0], -t[0], -n[0], w[0])


@mustache(1, "Shopkeeper brush")
def f(p):
    low = [
        (19.4, 61),
        (21, 61.4),
        (26.4, 57.6),
        (29.4, 63.4),
        (31.4, 63.6),
        (35.6, 58.8),
        (39.4, 64.4),
        (41.4, 64.4),
        (45, 59.4),
        (48.8, 65),
        (50, 65),
    ]  # short tips, all of about the same length
    hair_lip(
        p, smooth([(50, 37.4), (41, 38), (32, 41.2), (24.4, 47), (19.8, 54), (18.8, 59.6)]) + low
    )


@mustache(2, "Film star")
def f(p):
    hair_lip(p, ribbon([(45.8, 47.8), (38, 46.6), (30, 47.6), (23.2, 50.8)], [4.6, 6, 5.6, 2.8]))


@mustache(3, "Biker horseshoe")
def f(p):
    hair_lip(
        p,
        [(50, 36.4)]
        + smooth(
            [
                (50, 36.4),
                (36, 37),
                (23, 40.2),
                (13.4, 47),
                (9, 56),
                (9.9, 65),
                (14, 74),
                (20.4, 81.6),
                (27, 86.8),
                (30.2, 87.9),
                (32, 86.2),
                (30.8, 82.6),
                (26.4, 75.4),
                (23, 68),
                (21.2, 61),
                (22.6, 55),
                (27.4, 50.2),
                (37, 48.2),
                (50, 47.8),
            ]
        ),
    )


@mustache(4, "Neat classic")
def f(p):
    hair_lip(
        p,
        ribbon(
            [(56, 43.8), (46, 43.8), (34, 45.4), (23, 49.6), (14.6, 56.4)],
            [12.4, 12.4, 12, 9.6, 4.4],
            0.8,
        ),
    )


@mustache(5, "Little chin tuft")
def f(p):
    hair_lip(
        p,
        [(50, 66.6)]
        + smooth(
            [
                (50, 66.6),
                (42.4, 66.4),
                (38.8, 67.6),
                (39, 70.6),
                (41.4, 76),
                (43.8, 81.4),
                (45.4, 84.4),
                (46.6, 84.2),
                (48, 81.4),
                (50, 78.6),
            ]
        ),
    )


# ------------------------------------------------ glasses: left half, middle line at x=100, the eye looks out at (53,50)
LENS = (90, 90, 90, 168)
SMOKE = (90, 90, 90, 206)


def rim(p, out, ins, fill=None):
    """ins: how thick the frame is, or its inner outline"""
    q = shrink(out, ins) if isinstance(ins, (int, float)) else ins
    p.shape(out, SOLID, False)
    p.rub(q, False)
    if fill:
        p.shape(q, fill, False)


def calm(p):
    """takes the last hardness off the edges, so that they stay smooth when they are shown large"""
    a = np.asarray(p.im).astype(float) / 255
    a[..., :3] *= a[..., 3:]
    a = np.asarray(
        Image.fromarray((a * 255).round().astype("uint8"), "RGBA").filter(
            ImageFilter.GaussianBlur(0.6 * p.fx)
        )
    ).astype(float)
    a[..., :3] *= 255 / np.maximum(a[..., 3:], 1)
    p.im = Image.fromarray(np.clip(a, 0, 255).round().astype("uint8"), "RGBA")


@glasses(1, "Bookworm")
def f(p):
    p.stroke([(84, 48), (101, 48)], 6.5, SOLID)
    rim(p, corners([(5.4, 22.5), (91, 22.5), (87, 85), (11, 85)], [19, 19, 23, 23]), 9.6)
    calm(p)


@glasses(2, "Reading corner")
def f(p):
    p.stroke([(84, 50), (101, 50)], 7, SOLID)
    rim(p, corners([(6.5, 25.5), (93, 25.5), (93, 79), (6.5, 79)], 17), 8.4)
    calm(p)


@glasses(3, "Professor rounds")
def f(p):
    p.stroke([(91, 49.6), (96.6, 48.4), (101, 48.2)], 4.4, SOLID)
    rim(p, ring(57.5, 53, 34.5, 34.5, n=120), 4.4)
    calm(p)


@glasses(4, "Calm ovals")
def f(p):
    p.stroke([(92, 51), (101, 51)], 6.5, SOLID)
    rim(p, ring(50.5, 52, 44, 30.6, n=160, full=0.93), 6.8)
    calm(p)


@glasses(5, "Garden party")
def f(p):
    t = math.radians(10.5)
    p.stroke([(88, 61), (101, 60)], 6, SOLID)
    rim(
        p,
        ring(50, 51.6, 45, 34, t, 160, egg=0.13),
        ring(53, 54.6, 36.6, 26.6, t + 0.03, 160, egg=0.12),
    )
    calm(p)  # two ovals, the inner one moved: heavy at the upper outer side, slim towards the nose


@glasses(6, "Highway patrol")
def f(p):
    top = [(101, 18.6), (82, 19.4), (62, 22.4), (42, 28), (25, 36.4), (13.6, 47.4), (9.4, 60)]
    p.shape(
        [
            (91, 24),
            (70, 24),
            (44, 28),
            (22, 38),
            (11, 50),
            (11, 62),
            (18, 76),
            (32, 86),
            (49, 89),
            (68, 85),
            (82, 73),
            (89, 55),
            (91.6, 38),
        ],
        LENS,
    )
    p.stroke([(90, 43), (95, 40), (101, 39)], 5.4, SOLID)
    p.stroke(top, [11, 11, 11.4, 11.6, 11.4, 10, 7], SOLID)
    calm(p)


@glasses(7, "Bodyguard")
def f(p):
    p.stroke([(8, 49), (16, 49)], 9, SOLID)
    p.stroke([(82, 46), (101, 46)], 8, SOLID)
    rim(p, corners([(9.5, 21.5), (91.5, 21.5), (91, 85), (10.5, 85)], 17), 9.6, SMOKE)
    calm(p)


@glasses(8, "Butterfly")
def f(p):
    p.shape(
        [
            (98, 41),
            (90, 37),
            (78, 29.6),
            (62, 24),
            (42, 22),
            (24, 25),
            (13, 33),
            (9.4, 46),
            (13, 60),
            (22, 72),
            (35, 79.4),
            (50, 79.6),
            (66, 73),
            (80, 62),
            (91, 51),
        ],
        LENS,
    )
    p.stroke(
        [
            (101, 41.4),
            (94, 39.6),
            (84, 33),
            (72, 27),
            (56, 23),
            (40, 22),
            (25, 24.6),
            (14.4, 32),
            (10, 43),
            (11.6, 55),
            (17.4, 65),
        ],
        [8, 8, 8.6, 9, 9.4, 9.6, 9.4, 8.6, 7, 4.4],
        SOLID,
    )
    calm(p)


# ------------------------------------------------ mole
@mole(1, "Beauty dot")
def f(p):
    p.oval(50, 50, 45, 45, SOLID)
